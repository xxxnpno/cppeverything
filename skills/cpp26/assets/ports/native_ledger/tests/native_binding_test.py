"""Tests call the real shared library; no mocked native implementation."""
import argparse
import base64
from concurrent.futures import ThreadPoolExecutor
import ctypes
import gc
import json
from pathlib import Path
import sys
import threading
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from binding import LedgerError, NativeLibrary

LIBRARY = None
CORPUS = None
OBSERVATIONS = []


class BindingTests(unittest.TestCase):
    def setUp(self):
        self.library = NativeLibrary(LIBRARY)

    def test_owned_results_outlive_and_ignore_original_buffer(self):
        owner = ctypes.c_void_p()
        data = ctypes.create_string_buffer(b"account\t9223372036854775807")
        self.assertEqual(self.library._open(data, len(data.value), ctypes.byref(owner)), 0)
        try:
            data.value = b"changed\t0"
            account, required, balance = ctypes.create_string_buffer(33), ctypes.c_size_t(), ctypes.c_int64()
            self.assertEqual(self.library._read(owner, 0, account, 33, ctypes.byref(required), ctypes.byref(balance)), 0)
            self.assertEqual((account.value, balance.value), (b"account", 2**63 - 1))
        finally:
            self.library._close(owner)

    def test_full_width_signed_values_and_order(self):
        with self.library.open(b"z\t9223372036854775807\na\t-9223372036854775808") as ledger:
            self.assertEqual(ledger.items(), [("a", -(2**63)), ("z", 2**63 - 1)])
        with self.library.open(b"a" * 32 + b"\t1") as ledger:
            self.assertEqual(ledger.items(), [("a" * 32, 1)])

    def test_idempotent_python_close_calls_native_close_once(self):
        calls = []
        original = self.library._close
        self.library._close = lambda handle: (calls.append(handle.value), original(handle))[-1]
        ledger = self.library.open(b"a\t1")
        ledger.close()
        ledger.close()
        with self.assertRaises(ValueError):
            ledger.items()
        del ledger
        gc.collect()
        self.assertEqual(len(calls), 1)

    def test_context_cleanup_on_python_exception_and_library_retention(self):
        ledger = self.library.open(b"a\t1")
        del self.library
        gc.collect()
        with self.assertRaisesRegex(RuntimeError, "caller"):
            with ledger:
                self.assertEqual(ledger.items(), [("a", 1)])
                raise RuntimeError("caller")
        with self.assertRaises(ValueError):
            ledger.items()

    def test_null_arguments_short_buffer_and_no_partial_output(self):
        with self.library.open(b"account\t7") as ledger:
            required, balance = ctypes.c_size_t(99), ctypes.c_int64(99)
            buffer = ctypes.create_string_buffer(b"unchanged")
            self.assertEqual(self.library._read(ledger._handle, 0, buffer, 1, ctypes.byref(required), ctypes.byref(balance)), 7)
            self.assertEqual((buffer.value, required.value, balance.value), (b"unchanged", 8, 99))
            self.assertEqual(self.library._read(ledger._handle, 1, buffer, len(buffer), ctypes.byref(required), ctypes.byref(balance)), 6)
            self.assertEqual((buffer.value, required.value, balance.value), (b"unchanged", 8, 99))
        self.assertEqual(self.library._count(None, ctypes.byref(required)), 1)
        self.assertEqual(self.library._open(None, 1, ctypes.byref(ctypes.c_void_p())), 1)

    def test_domain_error_is_typed_and_does_not_create_a_handle(self):
        for data, expected in [(b"a\tbad", 2), (b"a\t9223372036854775807\na\t1", 3), (b"x" * (1024 * 1024 + 1), 4)]:
            with self.assertRaises(LedgerError) as caught:
                self.library.open(data)
            self.assertEqual(caught.exception.status, expected)
        with self.assertRaises(TypeError):
            self.library.open("a\t1")

    def test_concurrent_read_and_close_have_only_complete_or_closed_outcomes(self):
        ledger = self.library.open(b"a\t1\nb\t2")
        barrier = threading.Barrier(5)
        def read():
            barrier.wait()
            try:
                return ledger.items()
            except ValueError:
                return "closed"
        with ThreadPoolExecutor(max_workers=4) as pool:
            readers = [pool.submit(read) for _ in range(4)]
            barrier.wait()
            ledger.close()
            for result in readers:
                self.assertIn(result.result(), ("closed", [("a", 1), ("b", 2)]))

    def test_many_owned_handles_release_normally(self):
        for _ in range(200):
            with self.library.open(b"a\t1") as ledger:
                self.assertEqual(ledger.items(), [("a", 1)])

    def test_full_independent_corpus_through_the_binding(self):
        manifest = json.loads(CORPUS.read_text(encoding="utf-8"))
        self.assertTrue(manifest["cases"])
        for case in manifest["cases"]:
            with self.subTest(case=case["id"]):
                data = ((CORPUS.parent / case["stdin_file"]).read_bytes() if "stdin_file" in case else
                        base64.b64decode(case["stdin_base64"]))
                try:
                    with self.library.open(data) as ledger:
                        output = "".join(f"{name}\t{balance}\n" for name, balance in ledger.items()).encode("ascii")
                    actual = (0, output, b"")
                except LedgerError as error:
                    names = {2: "invalid_record", 3: "overflow", 4: "input_too_large", 5: "too_many_accounts"}
                    actual = (2, b"", f"error={names.get(error.status, 'native_failure')}\n".encode("ascii"))
                expected = case["expect"]
                wanted = (expected["returncode"], base64.b64decode(expected["stdout_base64"]), expected["stderr"].encode("utf-8"))
                OBSERVATIONS.append({"id": case["id"], "ok": actual == wanted,
                                     "returncode": actual[0], "output_bytes": len(actual[1])})
                self.assertEqual(actual, wanted)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", required=True)
    parser.add_argument("--corpus", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    LIBRARY = args.library
    CORPUS = Path(args.corpus)
    result = unittest.main(argv=[sys.argv[0]], exit=False).result
    Path(args.output).write_text(json.dumps({"kind": "native-binding-tests", "ok": result.wasSuccessful(),
        "tests_run": result.testsRun, "corpus_cases": OBSERVATIONS,
        "python_leak_checking_disabled": "detect_leaks=0" in __import__('os').environ.get('ASAN_OPTIONS', '')}, indent=2), encoding="utf-8")
    raise SystemExit(0 if result.wasSuccessful() else 1)

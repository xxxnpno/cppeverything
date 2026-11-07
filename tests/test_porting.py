import base64
from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "skills/cpp26/scripts"))
from cppe_core.case_study import ledger_example
from cppe_core.cli import main
from cppe_core.execution import Observation, observe
from cppe_core.porting import load_manifest, run_port
from cppe_core.process import run
from cppe_core.scaffold import install_skill


class ExecutionTests(unittest.TestCase):
    @unittest.skipUnless(os.name == "nt", "Windows implicit batch interpretation")
    def test_batch_file_requires_an_explicit_interpreter(self):
        with tempfile.TemporaryDirectory() as temporary:
            script = Path(temporary) / "implicit.cmd"
            marker = Path(temporary) / "ran.txt"
            script.write_text('@echo unexpected>ran.txt\n')
            result = observe([str(script)], Path(temporary))
            self.assertEqual(result.failure, "launch")
            self.assertIn("interpreter", result.detail)
            self.assertFalse(marker.exists())

    def test_build_runner_kills_descendant_before_it_can_commit_a_side_effect(self):
        import time
        with tempfile.TemporaryDirectory() as temporary:
            marker = Path(temporary) / "survived.txt"
            child = "import time; from pathlib import Path; time.sleep(1.5); Path(" + repr(str(marker)) + ").write_text('survived')"
            parent = "import subprocess,sys,time; subprocess.Popen([sys.executable,'-c'," + repr(child) + "]); print('started',flush=True); time.sleep(5)"
            observed = run([sys.executable, "-c", parent], ROOT, timeout=0.5)
            self.assertTrue(observed["timed_out"])
            self.assertIn("started", observed["output"])
            time.sleep(1.7)
            self.assertFalse(marker.exists(), "Compiler/build descendants must not continue after timeout")

    def test_build_output_limit_is_reported_without_accepting_partial_success(self):
        observed = run([sys.executable, "-c", "print('x'*100000)"], ROOT, output_limit=8192)
        self.assertTrue(observed["output_limit_exceeded"])
        self.assertNotEqual(observed["returncode"], 0)
        self.assertIn("exceeded", observed["output"])

    def test_binary_output_and_literal_arguments_survive(self):
        observed = observe([sys.executable, "-c", "import sys; sys.stdout.buffer.write(sys.stdin.buffer.read()); "
                            "sys.stderr.buffer.write(sys.argv[1].encode())", "$(echo no); & literal"],
                           ROOT, b"\x00\xff\r\n\x1a")
        self.assertIsNone(observed.failure)
        self.assertEqual(observed.stdout, b"\x00\xff\r\n\x1a")
        self.assertEqual(observed.stderr, b"$(echo no); & literal")

    def test_timeout_keeps_partial_bytes_and_rejects_result(self):
        observed = observe([sys.executable, "-c", "import time; print('before', flush=True); time.sleep(20)"],
                           ROOT, timeout=0.3)
        self.assertEqual(observed.failure, "timeout")
        self.assertIn(b"before", observed.stdout)

    def test_output_limit_bounds_both_streams_combined(self):
        code = "import os;\nwhile True:\n os.write(1, b'x'*4096); os.write(2, b'y'*4096)"
        observed = observe([sys.executable, "-c", code], ROOT, output_limit=8192, timeout=5)
        self.assertEqual(observed.failure, "output_limit")
        self.assertLessEqual(len(observed.stdout) + len(observed.stderr), 8192)

    @unittest.skipUnless(os.name == "posix", "POSIX process-group cleanup")
    def test_descendant_holding_output_pipe_cannot_escape_deadline(self):
        code = "import subprocess,sys; subprocess.Popen([sys.executable,'-c','import time; time.sleep(20)'])"
        observed = observe([sys.executable, "-c", code], ROOT, timeout=0.3)
        self.assertEqual(observed.failure, "timeout")
        self.assertLess(observed.seconds, 3)


class PortTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.path = self.root / "port.json"
        self.document = {"schema_version": 1, "name": "test-port",
                         "reference": {"argv": ["{python}", "-c", "import sys; sys.stdout.buffer.write(sys.stdin.buffer.read())"]},
                         "candidate": {"argv": ["{python}", "-c", "import sys; sys.stdout.buffer.write(sys.stdin.buffer.read())"]},
                         "cases": [{"id": "binary", "stdin_base64": "AP8NGg==", "expect": {"returncode": 0}}]}

    def save(self):
        self.path.write_text(json.dumps(self.document), encoding="utf-8")

    def test_exact_binary_equivalence_and_golden_expectation(self):
        self.document["cases"][0]["expect"]["stdout_base64"] = "AP8NGg=="
        self.save()
        report = run_port(self.path)
        self.assertTrue(report["ok"])
        self.assertEqual(report["cases"][0]["reference"]["stdout"]["bytes"], 4)
        self.assertTrue(report["artifacts_unchanged"])

    def test_relative_path_search_is_based_on_command_cwd_and_selected_environment(self):
        directory = self.root / "isolated/bin"
        directory.mkdir(parents=True)
        executable = directory / ("local-tool.exe" if os.name == "nt" else "local-tool")
        executable.write_bytes(b"test-only executable resolution fixture")
        executable.chmod(0o755)
        self.document["candidate"] = {"argv": [executable.name], "cwd": "isolated", "env": {"PATH": "bin"}}
        self.save()
        _, commands, *_ = load_manifest(self.path)
        self.assertEqual(Path(commands["candidate"].argv[0]), executable)

    @unittest.skipUnless(os.name == "posix", "POSIX virtualenv interpreter symlinks")
    def test_executable_symlink_preserves_virtual_environment_identity(self):
        import venv
        environment = self.root / "environment"
        venv.EnvBuilder(with_pip=False, symlinks=True).create(environment)
        interpreter = environment / "bin/python"
        command = {"argv": [str(interpreter), "-c", "import sys; print(sys.prefix)"]}
        self.document["reference"] = self.document["candidate"] = command
        self.document["cases"] = [{"id": "venv", "expect": {"returncode": 0, "stdout": str(environment) + "\n"}}]
        self.save()
        report = run_port(self.path)
        self.assertTrue(report["ok"], report["cases"])

    @unittest.skipUnless(os.name == "posix", "POSIX symlink mutation control")
    def test_retargeted_artifact_symlink_invalidates_provenance(self):
        (self.root / "before").write_text("before")
        (self.root / "after").write_text("after")
        (self.root / "selected").symlink_to("before")
        self.document["candidate"]["artifacts"] = ["selected"]
        self.document["candidate"]["argv"] = ["{python}", "-c", "from pathlib import Path; import sys; "
            "Path('selected').unlink(); Path('selected').symlink_to('after'); sys.stdout.buffer.write(sys.stdin.buffer.read())"]
        self.save()
        report = run_port(self.path)
        self.assertEqual(report["exit_code"], 2)
        self.assertFalse(report["artifacts_unchanged"])

    def test_same_bad_reference_and_candidate_cannot_pass(self):
        self.document["cases"][0]["expect"]["stdout"] = "different"
        self.save()
        report = run_port(self.path)
        self.assertEqual(report["status"], "blocked")
        self.assertEqual(report["exit_code"], 2)
        self.assertIsNone(report["cases"][0]["candidate"])

    def test_one_non_utf8_byte_difference_is_not_replaced_away(self):
        self.document["candidate"]["argv"] = ["{python}", "-c", "import sys; sys.stdout.buffer.write(b'\\x00\\xfe\\r\\x1a')"]
        self.save()
        report = run_port(self.path)
        self.assertEqual(report["exit_code"], 1)
        self.assertEqual(report["cases"][0]["differences"], ["stdout"])

    def test_nonzero_contract_is_supported_without_accepting_crashes(self):
        self.document["reference"]["argv"] = self.document["candidate"]["argv"] = ["{python}", "-c", "raise SystemExit(2)"]
        self.document["cases"][0]["expect"] = {"returncode": 2, "stdout": "", "stderr": ""}
        self.save()
        self.assertTrue(run_port(self.path)["ok"])
        self.document["cases"][0]["expect"]["returncode"] = -11
        self.save()
        with self.assertRaises(ValueError):
            load_manifest(self.path)

    def test_misspelled_policy_and_duplicate_json_keys_fail_before_execution(self):
        self.document["cases"][0]["expext"] = {"returncode": 0}
        self.save()
        with patch("cppe_core.porting.observe") as execution:
            with self.assertRaises(ValueError):
                run_port(self.path)
            execution.assert_not_called()
        self.path.write_text('{"schema_version":1,"schema_version":1}', encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            load_manifest(self.path)

    def test_no_benchmark_runs_when_any_correctness_case_fails(self):
        self.document["cases"][0]["benchmark"] = True
        self.save()
        with patch("cppe_core.porting.observe", side_effect=[Observation(0, b"a", b"", 0.1),
                                                            Observation(0, b"b", b"", 0.1)]) as execute:
            report = run_port(self.path, benchmark=True)
        self.assertEqual(execute.call_count, 2)
        self.assertEqual(report["benchmarks"], [])
        self.assertFalse(report["ok"])

    def test_paired_samples_and_warmups_are_kept_but_not_mixed(self):
        self.document["cases"][0]["benchmark"] = True
        self.save()
        def simulated(argv, *args, **kwargs):
            return Observation(0, b"same", b"", 0.1)
        with patch("cppe_core.porting.observe", side_effect=simulated):
            report = run_port(self.path, benchmark=True, runs=3, warmup=2)
        row = report["benchmarks"][0]
        self.assertEqual(len(row["reference"]["samples_seconds"]), 3)
        self.assertEqual(len(row["observations"]), 10)
        self.assertEqual([record["actor"] for record in row["observations"][:4]],
                         ["reference", "candidate", "candidate", "reference"])
        self.assertEqual(row["reference_over_candidate_median_ratio"], 1)

    def test_changed_output_during_warmup_invalidates_timing_summary(self):
        self.document["cases"][0]["benchmark"] = True
        self.save()
        good = Observation(0, b"same", b"", 0.1)
        bad = Observation(0, b"changed", b"", 0.1)
        with patch("cppe_core.porting.observe", side_effect=[good, good, good, bad]):
            report = run_port(self.path, benchmark=True)
        self.assertFalse(report["ok"])
        self.assertEqual(report["benchmarks"][0]["status"], "unstable-or-failed")
        self.assertNotIn("reference_over_candidate_median_ratio", report["benchmarks"][0])

    def test_artifact_mutation_invalidates_otherwise_matching_outputs(self):
        artifact = self.root / "source.txt"
        artifact.write_text("before")
        self.document["candidate"]["artifacts"] = ["source.txt"]
        self.document["candidate"]["argv"] = ["{python}", "-c", "from pathlib import Path; import sys; "
                                                "Path('source.txt').write_text('after'); sys.stdout.buffer.write(sys.stdin.buffer.read())"]
        self.save()
        report = run_port(self.path)
        self.assertEqual(report["exit_code"], 2)
        self.assertFalse(report["artifacts_unchanged"])

    def test_json_cli_is_parseable_and_saves_failed_cases(self):
        self.document["candidate"]["argv"] = ["{python}", "-c", "print('wrong')"]
        self.save()
        output = io.StringIO()
        with redirect_stdout(output):
            code = main(["port", "check", str(self.path), "--json", "--output", str(self.root / "evidence.json")])
        self.assertEqual(code, 1)
        self.assertEqual(json.loads(output.getvalue()), json.loads((self.root / "evidence.json").read_text()))

    def test_installed_skill_generates_case_study_without_repository_imports(self):
        destination = install_skill(self.root, "codex")
        import subprocess
        result = subprocess.run([sys.executable, str(destination / "scripts/cppe.py"), "port", "example", str(self.root / "ledger")],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout)["cases"], 76)
        with self.assertRaises(ValueError):
            ledger_example(self.root / "ledger")


if __name__ == "__main__":
    unittest.main()

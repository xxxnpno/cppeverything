import json
import hashlib
import os
from pathlib import Path
from types import SimpleNamespace
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "skills/cpp26/scripts"))
from cppe_core.evaluation import TASKS, _selection_cases, _selection_oracle, evaluate, prepare
from cppe_core.execution import Observation
from cppe_core.lint import lint


class RankedSelectionTests(unittest.TestCase):
    def test_oracle_distinguishes_stdout_from_stderr(self):
        case = {"id": 0, "payloads": [], "scores": [], "expected_index": None}
        expected = ("index=none" + os.linesep).encode("ascii")
        with patch("cppe_core.evaluation._selection_cases", return_value=[case]):
            with patch("cppe_core.evaluation.observe", return_value=Observation(0, b"", expected, 0.1)):
                wrong = _selection_oracle(Path("unused"), ROOT)
            with patch("cppe_core.evaluation.observe", return_value=Observation(0, expected, b"", 0.1)):
                correct = _selection_oracle(Path("unused"), ROOT)
        self.assertFalse(wrong["ok"])
        self.assertTrue(correct["ok"])
    def test_bom_and_crlf_formatting_keep_exact_source_bytes_and_hashes(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "candidate"
            prepare("ranked_selection", root)
            interface = root / "src/selection.cppm"
            raw = b"\xef\xbb\xbf" + interface.read_text().replace("\n", "\r\n").encode("utf-8")
            interface.write_bytes(raw)
            def inspect(owned, *args, **kwargs):
                self.assertEqual((owned / "src/selection.cppm").read_bytes(), raw)
                return {"ok": False, "exit_code": 1, "stages": [{"name": "build", "status": "failed"}]}
            with patch("cppe_core.evaluation.verify", side_effect=inspect):
                result = evaluate("ranked_selection", root)
            self.assertTrue(result["interface"]["ok"])
            self.assertEqual(result["inputs"]["src/selection.cppm"], hashlib.sha256(raw).hexdigest())
    def test_prepared_task_keeps_new_facilities_and_only_its_smoke_test(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "candidate"
            prepare("ranked_selection", root)
            self.assertEqual(TASKS["ranked_selection"], ["function_ref", "optional_reference", "deleted_reason"])
            self.assertEqual(lint(root)["findings"], [])
            self.assertFalse((root / "src/total.cppm").exists())
            smoke = (root / "tests/selection_test.cpp").read_text()
            self.assertNotIn("rank_failure", smoke)
            cmake = (root / "CMakeLists.txt").read_text()
            self.assertIn("feature_function_ref", cmake)
            self.assertIn("feature_optional_reference", cmake)
            self.assertNotIn("NAME cli_smoke", cmake)

    def test_grader_owns_tests_and_config_instead_of_executing_candidate_overrides(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "candidate"
            prepare("ranked_selection", root)
            (root / "CMakeLists.txt").write_text('message(FATAL_ERROR "candidate build must not run")')
            (root / "cppe.toml").write_text("invalid TOML [")
            (root / "tests/selection_test.cpp").write_text("candidate fake passing tests")
            (root / "src/main.cpp").write_text("candidate main must not run")
            def inspect(owned, *args, **kwargs):
                self.assertNotEqual(owned, root)
                self.assertNotIn("candidate build must not run", (owned / "CMakeLists.txt").read_text())
                self.assertIn("rank_failure", (owned / "tests/selection_test.cpp").read_text())
                self.assertNotIn("candidate main must not run", (owned / "src/main.cpp").read_text())
                return {"ok": False, "exit_code": 1, "stages": [{"name": "build", "status": "failed"}]}
            with patch("cppe_core.evaluation.verify", side_effect=inspect) as check:
                result = evaluate("ranked_selection", root)
                check.assert_called_once()
            self.assertEqual(result["status"], "failed")

    def test_replacing_optional_reference_is_a_contract_failure_before_execution(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "candidate"
            prepare("ranked_selection", root)
            interface = root / "src/selection.cppm"
            interface.write_text(interface.read_text().replace("optional<const record&>", "optional<record>"))
            with patch("cppe_core.evaluation.verify") as check:
                result = evaluate("ranked_selection", root)
                check.assert_not_called()
            self.assertEqual(result["status"], "failed")
            self.assertFalse(result["interface"]["ok"])

    def test_oracle_fixed_cases_have_independently_known_winners(self):
        cases = _selection_cases()
        expected = [None, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 1, 1, 1, 1, 0]
        self.assertEqual([case["expected_index"] for case in cases[:16]], expected)
        self.assertEqual(len(cases), 80)
        self.assertEqual(len({case["id"] for case in cases}), 80)
        self.assertTrue(any(case["payloads"] != case["scores"] for case in cases))

    def test_unavailable_sanitizer_profile_is_blocked_before_compiling(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "candidate"
            prepare("ranked_selection", root)
            with patch("cppe_core.evaluation.os", SimpleNamespace(name="nt")), patch("cppe_core.evaluation.verify") as check:
                result = evaluate("ranked_selection", root, sanitize=True)
                check.assert_not_called()
            self.assertEqual((result["status"], result["exit_code"]), ("blocked", 2))

    def test_missing_build_tool_is_blocked_even_after_capability_probe(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "candidate"
            prepare("ranked_selection", root)
            proof = {"ok": False, "exit_code": 2,
                     "stages": [{"name": "capabilities", "status": "passed"}, {"name": "configure", "status": "failed"}]}
            with patch("cppe_core.evaluation.verify", return_value=proof):
                result = evaluate("ranked_selection", root)
            self.assertEqual((result["status"], result["exit_code"]), ("blocked", 2))

    def test_owned_configure_failure_is_infrastructure_not_candidate_failure(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "candidate"
            prepare("ranked_selection", root)
            proof = {"ok": False, "exit_code": 1, "stages": [{"name": "configure", "status": "failed"}]}
            with patch("cppe_core.evaluation.verify", return_value=proof):
                result = evaluate("ranked_selection", root)
            self.assertEqual((result["status"], result["exit_code"]), ("blocked", 2))

    def test_missing_or_binary_candidate_body_fails_without_scoring_setup_as_blocked(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "candidate"
            prepare("ranked_selection", root)
            body = root / "src/selection.cpp"
            body.unlink()
            with patch("cppe_core.evaluation.verify") as check:
                missing = evaluate("ranked_selection", root)
                body.write_bytes(b"\xff\x00")
                binary = evaluate("ranked_selection", root)
                check.assert_not_called()
            for report in (missing, binary):
                self.assertEqual((report["status"], report["exit_code"]), ("failed", 1))
                self.assertTrue(report["input_errors"])


if __name__ == "__main__":
    unittest.main()

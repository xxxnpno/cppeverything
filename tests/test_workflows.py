from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "skills/cpp26/scripts"))
from cppe_core.catalog import search_features
from cppe_core.cli import main
from cppe_core.evaluation import prepare, evaluate
from cppe_core.lint import check_source
from cppe_core.process import diagnostics, run
from cppe_core.verify import verify


class CatalogTests(unittest.TestCase):
    def test_search_returns_recipe_and_authoritative_source(self):
        result = search_features("optional borrow", True)
        self.assertEqual([item["id"] for item in result["features"]], ["optional_reference"])
        self.assertIn("std::optional<int&>", result["features"][0]["source"])
        self.assertTrue(result["features"][0]["source_url"].startswith("https://eel.is/"))

    def test_unknown_search_does_not_invent_a_feature(self):
        self.assertEqual(search_features("does-not-exist-abc")["features"], [])


class DiagnosticsTests(unittest.TestCase):
    def test_long_diagnostics_keep_first_cause_and_last_summary(self):
        output, truncated = diagnostics("first causal error\n" + "x" * 30000, "\nfinal linker summary")
        self.assertTrue(truncated)
        self.assertIn("first causal error", output)
        self.assertIn("final linker summary", output)
        self.assertLess(len(output), 16100)

    def test_timeout_keeps_output_produced_before_timeout(self):
        result = run([sys.executable, "-c", "import time; print('causal detail', flush=True); time.sleep(10)"], ROOT, 1)
        self.assertTrue(result["timed_out"])
        self.assertIn("causal detail", result["output"])


class PolicyTests(unittest.TestCase):
    def test_role_names_and_string_literals_do_not_trigger_template_rule(self):
        code = 'template <typename Element, class... ValueTypes> struct range {};\nauto text = "template <typename T>";'
        self.assertNotIn("CPPE009", [finding.rule for finding in check_source("sample.cpp", code)])

    def test_short_type_parameters_are_reported_at_their_own_line(self):
        findings = check_source("sample.cpp", "template <\n typename T, class... Ts, typename C2>\nstruct sample {};")
        short = [item for item in findings if item.rule == "CPPE009"]
        self.assertEqual(len(short), 3)
        self.assertEqual([item.line for item in short], [2, 2, 2])

    def test_deleted_special_members_are_not_manual_deallocation(self):
        source = 'struct resource { resource(const resource&) = delete("unique"); };'
        self.assertNotIn("CPPE004", [item.rule for item in check_source("sample.cpp", source)])
        self.assertIn("CPPE004", [item.rule for item in check_source("sample.cpp", "delete pointer;")])

    def test_modernization_warnings_do_not_claim_semantic_proof(self):
        source = "int main() { auto p = NULL; return std::move(result); }"
        rules = {item.rule for item in check_source("sample.cpp", source)}
        self.assertTrue({"CPPE010", "CPPE011", "CPPE012"}.issubset(rules))


class VerificationTests(unittest.TestCase):
    def test_policy_failure_saves_report_and_skips_execution(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "main.cpp").write_text("#include <vector>\n", encoding="utf-8")
            proof = verify(root, "does-not-exist")
            self.assertEqual(proof["exit_code"], 1)
            self.assertEqual(proof["stages"][0]["status"], "failed")
            self.assertTrue(all(item["status"] == "skipped" for item in proof["stages"][1:]))
            self.assertFalse(json.loads((root / "build/debug/verification.json").read_text())["ok"])

    def test_json_verify_failure_has_no_mixed_human_output(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "main.cpp").write_text("#include <vector>\n", encoding="utf-8")
            output = io.StringIO()
            with redirect_stdout(output):
                status = main(["verify", str(root), "--json"])
            self.assertEqual(status, 1)
            self.assertEqual(json.loads(output.getvalue())["kind"], "verification")


class EvaluationTests(unittest.TestCase):
    def test_prepare_preserves_existing_destination(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "keep.txt").write_text("keep", encoding="utf-8")
            with self.assertRaises(ValueError):
                prepare("checked_total", root)
            self.assertEqual((root / "keep.txt").read_text(), "keep")

    def test_missing_toolchain_is_blocked_not_a_model_success(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "task"
            prepare("checked_total", root)
            result = evaluate("checked_total", root, "does-not-exist-xyz")
            self.assertEqual(result["status"], "blocked")
            self.assertFalse(result["ok"])

    def test_interface_edits_fail_before_running_candidate_build_scripts(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "task"
            prepare("bounded_queue", root)
            interface = root / "src/queue.cppm"
            interface.write_text(interface.read_text().replace("int, 4", "int, 5"), encoding="utf-8")
            (root / "CMakeLists.txt").write_text("message(FATAL_ERROR \"candidate build must not execute\")", encoding="utf-8")
            result = evaluate("bounded_queue", root, "does-not-exist-xyz")
            self.assertEqual(result["status"], "failed")
            self.assertFalse(result["interface"]["ok"])

    def test_installed_skill_keeps_catalog_and_evaluation_assets(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "task"
            prepare("bounded_queue", root, "codex")
            entry = root / ".agents/skills/cpp26/scripts/cppe.py"
            result = subprocess.run([sys.executable, str(entry), "features", "optional borrow", "--json"], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(json.loads(result.stdout)["features"][0]["id"], "optional_reference")
            self.assertTrue((entry.parents[1] / "assets/evaluations/bounded_queue/grader.cpp").is_file())
            destination = Path(temporary) / "selection from installed skill"
            result = subprocess.run([sys.executable, str(entry), "eval", "prepare", "ranked_selection", str(destination)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue((destination / "src/selection.cppm").is_file())
            self.assertIn("function_ref", (destination / "src/selection.cppm").read_text())
            self.assertTrue((entry.parents[1] / "references/evaluation.md").is_file())
            self.assertEqual(list(entry.parents[1].rglob("selection_solution.cpp")), [])

"""Observable policy, filesystem and process behavior; no compiler required here."""
from contextlib import redirect_stdout, redirect_stderr
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "skills/cpp26/scripts"))
from cppe_core.cli import main
from cppe_core.lint import check_source, lint
from cppe_core.probes import rank
from cppe_core.process import run
from cppe_core.scaffold import init_project, install_skill


class SourcePolicyTests(unittest.TestCase):
    def rules(self, source, path="src/main.cpp"):
        return [f.rule for f in check_source(path, source)]

    def test_directives_comments_digraph_and_line_numbers(self):
        results = check_source("src/main.cpp", "// harmless #include\n/* prefix */ #include <vector>\n %:define X 1\n")
        self.assertEqual([(f.rule, f.line) for f in results], [("CPPE001", 2), ("CPPE001", 3)])

    def test_literals_and_comments_are_not_code(self):
        source = '''import std;
const auto message = R"tag(
#define ignored
using namespace std; new int;
)tag";
const auto x = "#include <vector>";
// new int; std::endl; \\
#include <ignored>
/* #include <ignored> */
'''
        self.assertEqual(self.rules(source), [])

    def test_spliced_directive_and_keyword(self):
        self.assertIn("CPPE001", self.rules("#inc\\\nlude <vector>\n"))
        self.assertIn("CPPE003", self.rules("using name\\\nspace std;"))

    def test_digit_separators_do_not_hide_later_code(self):
        self.assertEqual(self.rules("auto n = 1'000;\n#define BAD 1\n"), ["CPPE001"])

    def test_header_unit_and_missing_module_are_errors(self):
        self.assertIn("CPPE007", self.rules("import <vector>;"))
        self.assertIn("CPPE008", self.rules("import std;", "src/core.cppm"))
        self.assertEqual(self.rules("export module core:types;", "src/core.cppm"), [])
        self.assertIn("CPPE002", self.rules("", "src/core.hpp"))

    def test_boundary_only_relaxes_header_preprocessor_policy(self):
        results = check_source("src/platform/wrapper.hpp", "#include <x.h>\nusing namespace std;", True)
        self.assertEqual([f.rule for f in results], ["CPPE003"])

    def test_all_source_extensions_and_strict_warning_behavior(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for suffix in (".CPP", ".cc", ".cxx", ".ixx"):
                (root / f"x{suffix}").write_text("export module x;\nusing namespace std;", encoding="utf-8")
            self.assertEqual(lint(root)["files_scanned"], 4)
            self.assertTrue(lint(root)["ok"])
            with redirect_stdout(io.StringIO()):
                self.assertEqual(main(["lint", str(root), "--strict"]), 1)

    def test_empty_scan_fails_and_missing_roots_are_not_silent(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            self.assertFalse(lint(root)["ok"])
            (root / "cppe.toml").write_text('[scan]\nroots=["missing"]\n', encoding="utf-8")
            with self.assertRaises(ValueError):
                lint(root)

    def test_explicit_boundary_and_build_exclusion(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "src/platform").mkdir(parents=True)
            (root / "build").mkdir()
            (root / "src/platform/api.hpp").write_text("#include <api.h>", encoding="utf-8")
            (root / "build/generated.cpp").write_text("#define X 1", encoding="utf-8")
            (root / "cppe.toml").write_text('[policy]\nallow_preprocessor=["src/platform/*"]', encoding="utf-8")
            result = lint(root)
            self.assertTrue(result["ok"])
            self.assertEqual(result["files_scanned"], 1)
            self.assertEqual(result["boundaries"], ["src/platform/api.hpp"])

    def test_scan_cannot_escape_project(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "cppe.toml").write_text('[scan]\nroots=[".."]', encoding="utf-8")
            with self.assertRaises(ValueError):
                lint(root)


class InstallationTests(unittest.TestCase):
    def test_init_substitutes_identity_and_records_requirements(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "app"
            init_project(root, "test_app", ["reflection", "contracts"])
            self.assertIn("export module test_app.total;", (root / "src/total.cppm").read_text())
            self.assertIn('"reflection", "contracts"', (root / "cppe.toml").read_text())
            self.assertTrue((root / "tests/features/reflection.cpp").is_file())
            self.assertIn("feature_contracts", (root / "CMakeLists.txt").read_text())
            presets = json.loads((root / "CMakePresets.json").read_text())
            self.assertEqual(presets["configurePresets"][0]["cacheVariables"]["CPPE_FEATURE_FLAGS"], "-fcontracts;-freflection")
            self.assertTrue(lint(root)["ok"])
            self.assertEqual(lint(root)["findings"], [])
            for file in root.rglob("*"):
                if file.is_file():
                    self.assertNotIn("cppe_demo", file.read_text(encoding="utf-8"))

    def test_init_refuses_overwrite_without_changing_existing_files(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            existing = root / "README.md"
            existing.write_text("keep this", encoding="utf-8")
            with self.assertRaises(ValueError):
                init_project(root, "app", [])
            self.assertEqual(existing.read_text(), "keep this")
            self.assertEqual(list(root.iterdir()), [existing])

    def test_invalid_name_does_not_create_project(self):
        with tempfile.TemporaryDirectory() as temporary:
            for name in ("../escape", "BadName", "x;whoami", "", "a" * 49):
                destination = Path(temporary) / "app"
                with self.assertRaises(ValueError):
                    init_project(destination, name, [])
                self.assertFalse(destination.exists())

    def test_copied_skill_is_self_contained_and_non_overwriting(self):
        with tempfile.TemporaryDirectory(prefix="cppe space ") as temporary:
            project = Path(temporary)
            for agent in ("codex", "claude"):
                installed = install_skill(project, agent)
                entry = installed / "scripts/cppe.py"
                result = subprocess.run([sys.executable, str(entry), "init", str(project / agent), "--name", "installed_app"], capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertTrue((project / agent / "src/total.cppm").is_file())
                with self.assertRaises(ValueError):
                    install_skill(project, agent)


class EvidenceTests(unittest.TestCase):
    def test_capability_ranking_prioritizes_required_profile_then_coverage(self):
        def report(version, count, ok=True):
            return {"version": version, "capability_count": count, "ok": ok}
        reports = [report("18.0.0", 10, False), report("17.0.0", 7), report("16.2.0", 8), report("16.1.0", 8)]
        self.assertEqual([r["version"] for r in rank(reports)], ["16.2.0", "16.1.0", "17.0.0", "18.0.0"])

    def test_process_preserves_literal_arguments(self):
        argument = "a b; $HOME `literal`"
        result = run([sys.executable, "-c", "import sys; print(sys.argv[1])", argument], ROOT)
        self.assertEqual(result["returncode"], 0)
        self.assertEqual(result["output"].strip(), argument)

    def test_process_timeout_is_a_failure(self):
        result = run([sys.executable, "-c", "import time; time.sleep(10)"], ROOT, timeout=1)
        self.assertNotEqual(result["returncode"], 0)

    def test_json_lint_has_valid_structure_and_exit_code(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "main.cpp").write_text("#include <vector>\n", encoding="utf-8")
            output = io.StringIO()
            with redirect_stdout(output):
                status = main(["lint", str(root), "--json"])
            self.assertEqual(status, 1)
            result = json.loads(output.getvalue())
            self.assertFalse(result["ok"])
            self.assertEqual(result["findings"][0]["rule"], "CPPE001")

    def test_missing_compiler_is_an_actionable_failure(self):
        output = io.StringIO()
        with redirect_stderr(output):
            status = main(["doctor", "--cxx", "cppe-nonexistent-compiler-12345"])
        self.assertEqual(status, 2)
        self.assertIn("Compiler not found", output.getvalue())


if __name__ == "__main__":
    unittest.main()

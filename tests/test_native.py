from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "skills/cpp26/scripts"))
from cppe_core.case_study import ledger_example
from cppe_core.cli import main
from cppe_core.lint import lint
from cppe_core.scaffold import install_skill


class NativeGenerationTests(unittest.TestCase):
    def test_cli_generates_portable_owned_native_workspace_and_keeps_cli_manifest(self):
        with tempfile.TemporaryDirectory(prefix="cppe native ") as temporary:
            project = Path(temporary) / "project"
            output = io.StringIO()
            with redirect_stdout(output):
                self.assertEqual(main(["port", "example", str(project), "--library"]), 0)
            report = json.loads(output.getvalue())
            self.assertTrue(report["native_library"])
            policy = tomllib.loads((project / "cppe.toml").read_text())
            self.assertEqual(policy["toolchain"]["required_features"], ["checked_add", "function_ref"])
            result = lint(project)
            self.assertTrue(result["ok"])
            self.assertEqual(result["findings"], [])
            self.assertEqual(len(result["boundaries"]), 5)
            cli = json.loads((project / "port.json").read_text())
            native = json.loads((project / "port-native.json").read_text())
            self.assertEqual(cli["cases"], native["cases"])
            self.assertNotEqual(cli["candidate"]["argv"], native["candidate"]["argv"])
            with self.assertRaises(ValueError):
                ledger_example(project, library=True)

    def test_installed_skill_contains_native_build_binding_and_c_consumer(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            skill = install_skill(root, "codex")
            project = root / "native"
            result = subprocess.run([sys.executable, str(skill / "scripts/cppe.py"), "port", "example", str(project), "--library"],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue((project / "tests/c_consumer.c").is_file())
            self.assertTrue((project / "binding.py").is_file())
            self.assertTrue((project / "src/abi_guard.cppm").is_file())


if __name__ == "__main__":
    unittest.main()

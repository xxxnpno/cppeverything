"""Guard the source distribution consumed by both plugin hosts."""
import json
from pathlib import Path
import re
import unittest
from urllib.parse import unquote, urlsplit

from native_cli import ROOT, SKILL, invoke, requires_native


def metadata(path):
    return json.loads((ROOT / path).read_bytes())


class DistributionTests(unittest.TestCase):
    def test_host_manifests_use_the_same_release(self):
        codex = metadata("plugin.json")
        claude = metadata(".claude-plugin/plugin.json")
        for key in ("name", "version", "repository", "license"):
            self.assertEqual(codex[key], claude[key], key)
        for catalog in (".agents/plugins/marketplace.json", ".claude-plugin/marketplace.json"):
            self.assertIn(codex["name"], [entry["name"] for entry in metadata(catalog)["plugins"]])
        build = (SKILL / "native/CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn(f"project(cppe_native VERSION {codex['version']} ", build)

    @requires_native
    def test_compiled_version_matches_the_installed_package(self):
        self.assertEqual(invoke("--version", as_json=False, expected=0).strip(), metadata("plugin.json")["version"])

    def test_copy_contains_runtime_assets_and_skill_links(self):
        for name in ("native/src/main.cpp", "native/.clang-format", "assets/assembly/assembly.css",
                     "assets/benchmark/benchmark.cmake", "assets/ports/seeded-ledger.json",
                     "assets/evaluations/ranked_selection/oracle.json", "assets/evaluations/checked_total/oracle.json"):
            self.assertTrue((SKILL / name).is_file(), name)
        self.assertFalse((SKILL / "scripts/cppe_core").exists())
        documents = [SKILL / "SKILL.md", *(SKILL / "references").glob("*.md")]
        for document in documents:
            for link in re.findall(r"\[[^\]]+\]\(([^)]+)\)", document.read_text(encoding="utf-8")):
                parsed = urlsplit(link)
                if parsed.scheme or not parsed.path:
                    continue
                target = (document.parent / unquote(parsed.path)).resolve()
                self.assertTrue(target.is_relative_to(SKILL) and target.exists(), (document.name, link))


if __name__ == "__main__":
    unittest.main()

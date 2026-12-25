"""Native CLI migration checks against the v0.5 Python oracle and independent cases."""
import argparse
from dataclasses import asdict
import json
import os
import random
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests/oracle"))
from cppe_core.catalog import search_features
from cppe_core.lint import check_source
from cppe_core.scaffold import init_project


def diagnostic_corpus(project, run):
    """Compare every rule and line number on mixed code, comments, literals and splices."""
    rng = random.Random(261225)
    corpus = [
        "using namespace std;", "std :: endl;", "x = NULL;", "std::enable_if_t<true, int> value;",
        "using /*x*/ namespace\nstd;", "struct X { X()=delete; };", "delete [] values;", "int\nmain ( ) {}",
        "import <array>;", "export\nimport <string>;", "#include <stuff>", "  %:define BAD 1",
        'auto s = "new int; using namespace std; #define";', "auto c = '\\'';", "auto x = 1'000'000;",
        "auto p = reinterpret_cast<int*>(ptr);", "return std :: move ( result ) ;", "return std::move(f.x);",
        "template <class T, typename... Ts> struct pack {};", "template<typename T1, class Té> struct X {};",
        "template<class Element, typename ValueType> struct values {};", "void increment() { ++counter; }",
        "void *a = malloc(4); free(a);", "auto p = calloc(4, 8); p = realloc(p, 32);",
        '// continued \\\n#define ignored', '  #inc\\\nlude <vector>', "/* #include */ #pragma once",
        'auto s = u8R"tag(\n#define ignored\nusing namespace std;\n)tag";', "auto size = std::size_t{};",
        "auto value = 12; // free(NULL)", "using nam\\\nespace std;", 'auto s = LR"x(// #include)x";',
        "renew(); auto newly_allocated = true;", "auto λ = 42;", "std::endl_more;", "return std::move(*p);",
    ]
    project.mkdir()
    expected = []
    for index in range(32):
        relative = f"sample{index:02}.cpp"
        source = "\n".join(rng.choices(corpus, k=96)) + "\n"
        (project / relative).write_text(source, encoding="utf-8", newline="\n")
        expected.extend(asdict(finding) for finding in check_source(relative, source))
    report = json.loads(run("lint", project, "--strict", "--json", expected=1).stdout)
    actual = report["findings"]
    if expected != actual:
        index = next((i for i, (a, b) in enumerate(zip(expected, actual)) if a != b), min(len(expected), len(actual)))
        raise AssertionError(("diagnostic mismatch", index, expected[index:index+2], actual[index:index+2]))
    return {"kind": "seeded-source-policy", "seed": 261225, "files": 32, "snippets": 3072,
            "findings": len(actual), "ok": True}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cli", required=True)
    parser.add_argument("--output", default="reports/self-hosting.json")
    args = parser.parse_args()
    executable = Path(args.cli).resolve()
    observations = []
    without_python = dict(os.environ, CPPE_PYTHON="definitely-missing-cppe-python", PATH="")
    isolated_features = subprocess.run([str(executable),"features","reflection","--json"],env=without_python,capture_output=True,timeout=30)
    assert isolated_features.returncode == 0 and json.loads(isolated_features.stdout)["features"][0]["id"] == "reflection"
    observations.append({"kind":"native-feature-search-without-python-or-path","ok":True})

    def run(*arguments, expected=0):
        result = subprocess.run([str(executable), *map(str, arguments)], capture_output=True, timeout=30)
        if result.returncode != expected:
            raise AssertionError((arguments, result.returncode, result.stdout, result.stderr))
        return result

    for query in ("", "reflection", "optional borrow", "nonsense", "function_ref", "pack"):
        expected = search_features(query, include_source=True)
        actual = json.loads(run("features", query, "--source", "--json", expected=0 if expected["features"] else 1).stdout)
        for report in (expected, actual):
            for item in report["features"]:
                item["recipe_path"] = str(Path(item["recipe_path"]).resolve())
        if actual != expected:
            raise AssertionError(("feature parity", query))
        observations.append({"kind": "feature-search", "query": query, "ok": True})

    with tempfile.TemporaryDirectory(prefix="cppe-native-parity-") as temporary:
        base = Path(temporary)
        observations.append(diagnostic_corpus(base / "mixed corpus", run))
        cases = [
            ("src/main.cpp", "// harmless #include\n/* prefix */ #include <vector>\n %:define X 1\n", False),
            ("src/main.cpp", 'import std;\nconst auto text = R"tag(\n#define ignored\nusing namespace std; new int;\n)tag";\n', False),
            ("src/main.cpp", '// continued comment \\\n#include <ignored>\n', False),
            ("src/main.cpp", "#inc\\\nlude <vector>\nusing name\\\nspace std;", False),
            ("src/main.cpp", "auto n = 1'000;\n#define BAD 1\n", False),
            ("src/main.cpp", "import <vector>;\nint main() {}", False),
            ("src/core.cppm", "export module core:types;\n", False),
            ("src/core.cppm", "import std;\n", False),
            ("src/core.hpp", "", False),
            ("src/platform/api.hpp", "#include <api.h>\nusing namespace std;", True),
            ("src/core.cpp", 'struct owned { owned(const owned&) = delete("borrow"); };\n', False),
            ("src/core.cpp", "template<class T, typename... Ts> auto f(T) -> void;", False),
            ("src/core.cpp", "template<class T1, class Element, class Té> auto f() -> void;", False),
            ("src/core.cpp", 'const auto text = u8R"x( #define bad\n new int; )x";\n', False),
            ("src/core.cpp", "return std::move(result);\nNULL; std::enable_if_t<true,int>{}; std::endl;", False),
            ("src/core.cpp", "\ufeffimport std;\n", False),
        ]
        for index, (relative, source, allowed) in enumerate(cases):
            project = base / f"lint-{index}"
            file = project / relative
            file.parent.mkdir(parents=True)
            file.write_text(source, encoding="utf-8", newline="\n")
            if allowed:
                (project / "cppe.toml").write_text('[policy]\nallow_preprocessor=["src/platform/*"]\n', encoding="utf-8")
            expected = [asdict(finding) for finding in check_source(relative, source, allowed)]
            status = 1 if any(row["severity"] == "error" for row in expected) else 0
            actual = json.loads(run("lint", project, "--json", expected=status).stdout)
            if actual["findings"] != expected:
                raise AssertionError(("lint parity", index, expected, actual))
            observations.append({"kind": "source-policy", "case": index, "ok": True})

        for index, features in enumerate(([], ["reflection", "contracts"], ["function_ref", "optional_reference", "deleted_reason"])):
            expected_root, actual_root = base / f"python-{index}", base / f"native-{index}"
            init_project(expected_root, "test_app", ["checked_add", *features])
            command = ["init", actual_root, "--name", "test_app"]
            for feature in features:
                command.extend(["--require", feature])
            run(*command)
            expected_files = {path.relative_to(expected_root).as_posix(): path.read_bytes() for path in expected_root.rglob("*") if path.is_file()}
            actual_files = {path.relative_to(actual_root).as_posix(): path.read_bytes() for path in actual_root.rglob("*") if path.is_file()}
            if actual_files != expected_files:
                names = sorted(set(actual_files) | set(expected_files))
                raise AssertionError(("scaffold parity", features, [name for name in names if actual_files.get(name) != expected_files.get(name)]))
            run("lint", actual_root, "--strict")
            run("init", actual_root, "--name", "test_app", expected=2)
            observations.append({"kind": "scaffold-byte-parity", "features": features, "files": len(actual_files), "ok": True})

        project = base / "project with spaces and λ"
        project.mkdir()
        run("install", "--project", project, "--agent", "codex")
        skill = project / ".agents/skills/cpp26"
        assert (skill / "native/CMakeLists.txt").is_file()
        assert (skill / "assets/probes/reflection.cpp").is_file()
        assert (skill / "references/features.json").is_file()
        run("install", "--project", project, "--agent", "codex", expected=2)
        isolated = dict(os.environ, CPPE_SKILL_ROOT=str(skill))
        result = subprocess.run([str(executable), "features", "reflection", "--json"], cwd=base,
                                env=isolated, capture_output=True, timeout=30)
        assert result.returncode == 0 and json.loads(result.stdout)["features"][0]["id"] == "reflection"
        observations.append({"kind": "copied-skill-assets-and-non-overwrite", "ok": True})

    report = {"schema_version": 1, "kind": "native-self-hosting", "baseline_commit": "4856f21d592b66b3da7c8dacfa649603298d98db",
              "scope": "Distribution, feature search, generation, lint parity and installation. Separate suites exercise builds, ports, grading and assembly.",
              "ok": True, "observations": observations}
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"{len(observations)} native CLI self-hosting checks passed")


if __name__ == "__main__":
    main()

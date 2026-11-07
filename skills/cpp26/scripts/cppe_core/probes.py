"""Probe real syntax, library linkage and execution, not feature/version guesses."""
from datetime import datetime, timezone
from pathlib import Path
import os
import re
import shutil
import tempfile

from .process import run

FEATURES = {
    "expected": ([], '''import std;
int main() { std::expected<int, int> x{42}; return x.value_or(0) == 42 ? 0 : 1; }
'''),
    "print": ([], '''import std;
int main() { std::println("cppeverything: print works"); }
'''),
    "inplace_vector": ([], '''import std;
int main() { std::inplace_vector<int, 4> v; v.push_back(7); return v[0] == 7 ? 0 : 1; }
'''),
    "pack_indexing": ([], '''template <typename... T>
constexpr auto first(T... values) { return values...[0]; }
static_assert(first(42, 1.0) == 42);
int main() { return first(0, 1); }
'''),
    "reflection": (["-freflection"], '''import std;
struct point { int x; double y; };
static_assert(std::meta::is_type(^^point));
static_assert(std::meta::identifier_of(^^point) == "point");
int main() { return 0; }
'''),
    "contracts": (["-fcontracts"], '''int positive(int x) pre(x > 0) post(r: r > 0) { return x; }
int main() { contract_assert(positive(1) == 1); return 0; }
'''),
    "execution": ([], '''import std;
int main() {
    auto result = std::this_thread::sync_wait(std::execution::just(42));
    return result && std::get<0>(*result) == 42 ? 0 : 1;
}
'''),
    "trivial_union": ([], '''import std;
union storage { std::string value; };
static_assert(std::is_trivially_default_constructible_v<storage>);
static_assert(std::is_trivially_destructible_v<storage>);
int main() { storage value; return 0; }
'''),
}


def find_compiler(value: str) -> str:
    found = shutil.which(value)
    if not found:
        raise ValueError(f"Compiler not found: {value}. Pass --cxx /absolute/path/to/g++.")
    return str(Path(found).resolve())


def _compile_probe(cxx: str, root: Path, name: str, flags: list[str], source: str,
                   link_flags: list[str], timeout: int, cache: dict) -> dict:
    # Different flags get different module caches. Never reuse a BMI across profiles.
    key = tuple(flags)
    if key not in cache:
        folder = root / f"profile-{len(cache)}"
        folder.mkdir()
        bootstrap = folder / "bootstrap.cpp"
        bootstrap.write_text("import std;\nint main() { return 0; }\n", encoding="utf-8")
        step = run([cxx, "-std=c++26", "-fmodules", *flags, "--compile-std-module",
                    "-c", str(bootstrap), "-o", "bootstrap.o"], folder, timeout)
        cache[key] = (folder, step)
    folder, bootstrap_step = cache[key]
    if bootstrap_step["returncode"]:
        return {"supported": False, "flags": flags, "stage": "std-module",
                "steps": [bootstrap_step]}
    source_path = folder / f"{name}.cpp"
    source_path.write_text(source, encoding="utf-8")
    exe = folder / (name + (".exe" if os.name == "nt" else ""))
    compile_step = run([cxx, "-std=c++26", "-fmodules", *flags, str(source_path),
                        *link_flags, "-o", str(exe)], folder, timeout)
    steps = [compile_step]
    if compile_step["returncode"] == 0:
        steps.append(run([str(exe)], folder, min(timeout, 15)))
    return {"supported": all(s["returncode"] == 0 for s in steps), "flags": flags,
            "stage": "run" if len(steps) == 2 else "compile-link", "steps": steps}


def doctor(compiler: str, required: list[str], timeout: int = 180) -> dict:
    cxx = find_compiler(compiler)
    identity = run([cxx, "--version"], Path.cwd(), timeout)
    version = run([cxx, "-dumpfullversion"], Path.cwd(), timeout)
    machine = run([cxx, "-dumpmachine"], Path.cwd(), timeout)
    is_gcc = identity["returncode"] == 0 and re.search(r"Free Software Foundation|GCC", identity["output"]) is not None
    if not is_gcc:
        raise ValueError("This release probes GCC/g++ only. Other compilers need their own module adapters.")
    # libstdc++ documents this library for print/contracts; some distributions require it.
    library = run([cxx, "-print-file-name=libstdc++exp.a"], Path.cwd(), timeout)
    link_flags = ["-lstdc++exp"] if Path(library["output"].strip()).is_file() else []
    report = {"schema_version": 1, "timestamp_utc": datetime.now(timezone.utc).isoformat(),
              "compiler": cxx, "identity": identity["output"].splitlines()[0],
              "version": version["output"].strip(), "target": machine["output"].strip(),
              "link_flags": link_flags, "required": ["modules", "expected", "print", *required],
              "features": {}}
    with tempfile.TemporaryDirectory(prefix="cppe-probes-") as temporary:
        root = Path(temporary)
        cache = {}
        base = _compile_probe(cxx, root, "import_std", [],
                              "import std;\nint main() { std::vector<int> v{1}; return v[0] - 1; }\n",
                              link_flags, timeout, cache)
        report["features"]["import_std"] = base
        if base["supported"]:
            folder, _ = cache[()]
            (folder / "sample.cppm").write_text("export module cppe_probe;\nimport std;\nexport int answer() { return std::vector<int>{42}[0]; }\n", encoding="utf-8")
            step = run([cxx, "-std=c++26", "-fmodules", "-c", "sample.cppm", "-o", "sample.o"], folder, timeout)
            (folder / "consumer.cpp").write_text("import cppe_probe;\nint main() { return answer() == 42 ? 0 : 1; }\n", encoding="utf-8")
            steps = [step]
            if step["returncode"] == 0:
                exe = folder / ("consumer.exe" if os.name == "nt" else "consumer")
                steps.append(run([cxx, "-std=c++26", "-fmodules", "consumer.cpp", "sample.o", *link_flags, "-o", str(exe)], folder, timeout))
                if steps[-1]["returncode"] == 0:
                    steps.append(run([str(exe)], folder, min(timeout, 15)))
            report["features"]["modules"] = {"supported": len(steps) == 3 and all(s["returncode"] == 0 for s in steps), "steps": steps, "flags": []}
            for name, (flags, source) in FEATURES.items():
                report["features"][name] = _compile_probe(cxx, root, name, flags, source, link_flags, timeout, cache)
        else:
            for name in ["modules", *FEATURES]:
                report["features"][name] = {"supported": False, "stage": "blocked-by-import-std", "steps": [], "flags": []}
    report["ok"] = all(report["features"][name]["supported"] for name in report["required"])
    report["capability_count"] = sum(v["supported"] for v in report["features"].values())
    return report


def rank(reports: list[dict]) -> list[dict]:
    def key(report):
        version = tuple(int(n) for n in re.findall(r"\d+", report["version"])[:3])
        return report["ok"], report["capability_count"], version
    return sorted(reports, key=key, reverse=True)

"""Probe real syntax, library linkage and execution, not feature/version guesses."""
from datetime import datetime, timezone
from pathlib import Path
import hashlib
import os
import re
import shutil
import tempfile

from .process import run

from .catalog import CATALOG, FEATURES, PROBE_ROOT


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
        bootstrap.write_text("import std;\nauto main() -> int {}\n", encoding="utf-8")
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


def artifact_fingerprint(cxx: str, timeout: int) -> dict:
    artifacts = {"driver": cxx}
    for key, option in [("frontend", "-print-prog-name=cc1plus"),
                        ("stdlib_archive", "-print-file-name=libstdc++.a"),
                        ("stdlib_modules", "-print-file-name=libstdc++.modules.json")]:
        step = run([cxx, option], Path.cwd(), timeout)
        path = Path(step["output"].strip())
        if step["returncode"] == 0 and path.is_file():
            artifacts[key] = str(path.resolve())
    result = {}
    for key, value in artifacts.items():
        path = Path(value)
        with path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        result[key] = {"path": str(path), "sha256": digest}
    return result


def doctor(compiler: str, required: list[str], timeout: int = 180, *, full: bool = True) -> dict:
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
    unknown = set(required) - FEATURES.keys()
    if unknown:
        raise ValueError(f"Unknown required features: {', '.join(sorted(unknown))}")
    common_flags = sorted({flag for name in required for flag in FEATURES[name][0]})
    selected = list(FEATURES) if full else list(dict.fromkeys(["expected", "print", *required]))
    report = {"schema_version": 1, "timestamp_utc": datetime.now(timezone.utc).isoformat(),
              "compiler": cxx, "identity": identity["output"].splitlines()[0],
              "version": version["output"].strip(), "target": machine["output"].strip(),
              "link_flags": link_flags, "profile_flags": common_flags,
              "artifacts": artifact_fingerprint(cxx, timeout), "scope": "catalog" if full else "required",
              "required": list(dict.fromkeys(["modules", "expected", "print", *required])),
              "features": {}}
    with tempfile.TemporaryDirectory(prefix="cppe-probes-") as temporary:
        root = Path(temporary)
        cache = {}
        base = _compile_probe(cxx, root, "import_std", common_flags,
                              "import std;\nauto main() -> int { std::vector<int> v{1}; return v[0] - 1; }\n",
                              link_flags, timeout, cache)
        report["features"]["import_std"] = base
        if base["supported"]:
            folder, _ = cache[tuple(common_flags)]
            (folder / "sample.cppm").write_text("export module cppe_probe;\nimport std;\nexport auto answer() -> int { return std::vector<int>{42}[0]; }\n", encoding="utf-8")
            step = run([cxx, "-std=c++26", "-fmodules", *common_flags, "-c", "sample.cppm", "-o", "sample.o"], folder, timeout)
            (folder / "consumer.cpp").write_text("import cppe_probe;\nauto main() -> int { return answer() == 42 ? 0 : 1; }\n", encoding="utf-8")
            steps = [step]
            if step["returncode"] == 0:
                exe = folder / ("consumer.exe" if os.name == "nt" else "consumer")
                steps.append(run([cxx, "-std=c++26", "-fmodules", *common_flags, "consumer.cpp", "sample.o", *link_flags, "-o", str(exe)], folder, timeout))
                if steps[-1]["returncode"] == 0:
                    steps.append(run([str(exe)], folder, min(timeout, 15)))
            report["features"]["modules"] = {"supported": len(steps) == 3 and all(s["returncode"] == 0 for s in steps), "steps": steps, "flags": []}
            for name in selected:
                flags, source = FEATURES[name]
                flags = sorted(set(common_flags + flags))
                result = _compile_probe(cxx, root, name, flags, source, link_flags, timeout, cache)
                result.update(recipe_sha256=hashlib.sha256(source.encode()).hexdigest(),
                              source_url=CATALOG[name]["source_url"])
                report["features"][name] = result
        else:
            for name in ["modules", *selected]:
                report["features"][name] = {"supported": False, "stage": "blocked-by-import-std", "steps": [], "flags": []}
    report["ok"] = all(report["features"][name]["supported"] for name in report["required"])
    report["capability_count"] = sum(v["supported"] for v in report["features"].values())
    return report


def rank(reports: list[dict]) -> list[dict]:
    def key(report):
        version = tuple(int(n) for n in re.findall(r"\d+", report["version"])[:3])
        return report["ok"], report["capability_count"], version
    return sorted(reports, key=key, reverse=True)

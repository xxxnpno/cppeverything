"""Exercise a complete port and real C++ mutations. No model calls or speed gate."""
import argparse
import json
import os
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "skills/cpp26/scripts"))
from cppe_core.case_study import ledger_example
from cppe_core.porting import run_port
from cppe_core.process import run
from cppe_core.verify import verify


def exercise(project, compiler, sanitize):
    ledger_example(project)
    records = []

    def record(name, expected, actual, evidence):
        records.append({"name": name, "expected": expected, "actual": actual, "report": evidence})
        print(f"{name}: {actual}", flush=True)

    executable = "cppe_ledger.exe" if os.name == "nt" else "cppe_ledger"
    profiles = [("Debug", False), ("Release", False)] + ([("Debug", True)] if sanitize else [])
    for mode, instrumented in profiles:
        build = project / "build" / (mode.lower() + ("-sanitize" if instrumented else ""))
        proof = verify(project, compiler, mode, sanitize=instrumented)
        record(build.name + "-verification", True, proof["ok"], proof)
        if not proof["ok"]:
            return records
        comparison = run_port(project / "port.json", candidate=str(build / executable))
        record(build.name + "-differential", "passed", comparison["status"], comparison)
        if not comparison["ok"]:
            return records
    measurements = run_port(project / "port.json", benchmark=True, runs=7, warmup=1)
    record("paired-measurements", "passed", measurements["status"], measurements)
    # Mutants retain a successful CMake build and the original interface. The
    # external reference/fixtures, rather than candidate-controlled tests, reject them.
    implementation = project / "src/ledger.cpp"
    main = project / "src/main.cpp"
    originals = {implementation: implementation.read_text(encoding="utf-8"),
                 main: main.read_text(encoding="utf-8")}
    mutations = [
        ("reverse-output-order", implementation, "std::ranges::sort(result, {},", "std::ranges::sort(result, std::ranges::greater{},"),
        ("partial-output-on-error", main, 'if (!result) { std::cerr', 'if (!result) { std::cout << "partial\\n"; std::cerr'),
    ]
    try:
        for name, path, old, new in mutations:
            if old not in originals[path]:
                raise ValueError(f"Mutation no longer applies: {name}")
            path.write_text(originals[path].replace(old, new), encoding="utf-8")
            built = run(["cmake", "--build", str(project / "build/release"), "--parallel", "2"], project)
            record(name + "-build", 0, built["returncode"], built)
            if built["returncode"]:
                return records
            comparison = run_port(project / "port.json")
            record(name, "failed", comparison["status"], comparison)
            path.write_text(originals[path], encoding="utf-8")
    finally:
        for path, content in originals.items():
            path.write_text(content, encoding="utf-8")
    restored = run(["cmake", "--build", str(project / "build/release"), "--parallel", "2"], project)
    record("restored-build", 0, restored["returncode"], restored)
    if restored["returncode"] == 0:
        comparison = run_port(project / "port.json")
        record("restored-differential", "passed", comparison["status"], comparison)
    return records


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--output", default="reports/porting-controls.json")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cppe-port-controls-") as temporary:
        records = exercise(Path(temporary) / "ledger", args.cxx, args.sanitize)
    report = {"schema_version": 1, "kind": "port-controls", "model_calls": 0,
              "ok": all(row["expected"] == row["actual"] for row in records), "cases": records}
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

"""One release/trunk pipeline: discover, then test every successful recipe together."""
import argparse
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "skills/cpp26/scripts"))
from cppe_core.catalog import FEATURES
from cppe_core.probes import doctor
from cppe_core.scaffold import init_project
from cppe_core.verify import verify


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--project", default="build/sample")
    parser.add_argument("--reports", default="reports")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    project, reports = Path(args.project).resolve(), Path(args.reports).resolve()
    if project.exists() and (not project.is_dir() or any(project.iterdir())):
        parser.error("--project must be empty; use a fresh directory for this complete pipeline")
    reports.mkdir(parents=True, exist_ok=True)
    evidence = doctor(args.cxx, ["reflection", "contracts"])
    (reports / "capabilities.json").write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    if not evidence["ok"]:
        print("Required compiler profile failed; inspect capabilities.json", flush=True)
        return 1
    selected = [name for name in FEATURES if evidence["features"][name]["supported"]]
    print("Testing combined profile:", selected, flush=True)
    init_project(project, "toolchain_sample", selected)
    profiles = [("Debug", False), ("Release", False)] + ([("Debug", True)] if args.sanitize else [])
    for mode, instrumented in profiles:
        name = "sanitizer" if instrumented else mode.lower()
        result = verify(project, args.cxx, mode, sanitize=instrumented, log=print)
        (reports / (name + "-verification.json")).write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        print(name, result["ok"], result.get("tests"), flush=True)
        if not result["ok"]:
            return result["exit_code"]
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

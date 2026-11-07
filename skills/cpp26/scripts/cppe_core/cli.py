"""Command-line interface shared by the repository and installed agent skill."""
import argparse
import json
from pathlib import Path
import sys
import tomllib

from . import __version__
from .lint import lint
from .catalog import FEATURES, search_features
from .probes import doctor, rank
from .verify import verify
from .evaluation import TASKS, prepare, evaluate
from .scaffold import init_project, install_skill


def emit(value: dict, output: str | None, as_json: bool) -> None:
    serialized = json.dumps(value, indent=2)
    if output:
        path = Path(output)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(serialized + "\n", encoding="utf-8")
    if as_json:
        print(serialized)


def show_doctor(report: dict) -> None:
    print(f"{report['identity']} [{report['target']}]")
    for name, feature in report["features"].items():
        print(f"  {'PASS' if feature['supported'] else 'UNAVAILABLE':11} {name}")
    print("Required profile: " + ("PASS" if report["ok"] else "FAIL"))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Give AI agents executable guidance for the newest usable C++.")
    parser.add_argument("--version", action="version", version=__version__)
    commands = parser.add_subparsers(dest="command", required=True)
    for name in ("doctor", "compare"):
        command = commands.add_parser(name, help="Compile, link and run capability probes" if name == "doctor" else "Rank GCC installations by verified capabilities")
        command.add_argument("--cxx", action="append" if name == "compare" else "store", default=[] if name == "compare" else "g++")
        command.add_argument("--require", action="append", choices=sorted(FEATURES), default=[])
        command.add_argument("--required-only", action="store_true", help="Probe only the baseline and required feature profile")
        command.add_argument("--timeout", type=int, default=180, help="Timeout per subprocess in seconds")
        command.add_argument("--json", action="store_true")
        command.add_argument("--output", help="Save the evidence as JSON")
    command = commands.add_parser("eval", help="Prepare or independently grade an agent task workspace")
    evaluations = command.add_subparsers(dest="eval_command", required=True)
    evaluations.add_parser("list", help="List available artifact-evaluation tasks")
    task = evaluations.add_parser("prepare", help="Create a deliberately unfinished task workspace")
    task.add_argument("task", choices=sorted(TASKS))
    task.add_argument("path")
    task.add_argument("--agent", choices=["codex", "claude", "portable"], help="Install the skill for an explicitly labeled skill-on arm")
    task = evaluations.add_parser("grade", help="Use grader-owned CMake/tests instead of the candidate's test suite")
    task.add_argument("task", choices=sorted(TASKS))
    task.add_argument("path")
    task.add_argument("--cxx", default="g++")
    task.add_argument("--build-type", choices=["Debug", "Release"], default="Release")
    task.add_argument("--timeout", type=int, default=300)
    task.add_argument("--json", action="store_true")
    task.add_argument("--output")
    command = commands.add_parser("features", help="Search source-backed feature recipes without running a compiler")
    command.add_argument("query", nargs="?", default="")
    command.add_argument("--source", action="store_true", help="Include the exact runnable recipe")
    command.add_argument("--json", action="store_true")
    command.add_argument("--output")
    command = commands.add_parser("lint", help="Check module/preprocessor policy (lexical, not semantic)")
    command.add_argument("path", nargs="?", default=".")
    command.add_argument("--strict", action="store_true", help="Fail on warnings as well as errors")
    command.add_argument("--json", action="store_true")
    command.add_argument("--output")
    command = commands.add_parser("init", help="Create a C++26 module project in an empty directory")
    command.add_argument("path")
    command.add_argument("--name", required=True)
    command.add_argument("--require", action="append", choices=sorted(FEATURES), default=[])
    command.add_argument("--agent", choices=["codex", "claude", "portable"], help="Install the skill inside the new project")
    command = commands.add_parser("install", help="Copy the self-contained skill into one project")
    command.add_argument("--project", required=True)
    command.add_argument("--agent", choices=["codex", "claude", "portable"], default="portable")
    command = commands.add_parser("verify", help="Lint, probe required capabilities, configure, build and run CTest")
    command.add_argument("path", nargs="?", default=".")
    command.add_argument("--cxx", default="g++")
    command.add_argument("--build-type", choices=["Debug", "Release"], default="Debug")
    command.add_argument("--sanitize", action="store_true")
    command.add_argument("--build-dir", help="Separate build directory for another compiler/flag profile")
    command.add_argument("--timeout", type=int, default=300)
    command.add_argument("--json", action="store_true")
    command.add_argument("--output")
    args = parser.parse_args(argv)
    try:
        if hasattr(args, "timeout") and args.timeout <= 0:
            raise ValueError("--timeout must be positive")
        if args.command == "eval":
            if args.eval_command == "list":
                for name, required in TASKS.items():
                    print(f"{name}: required features = {required}")
                return 0
            if args.eval_command == "prepare":
                result = prepare(args.task, Path(args.path), args.agent)
                print(json.dumps(result, indent=2))
                print(f"Task: {Path(args.path).resolve() / 'TASK.md'}")
                return 0
            report = evaluate(args.task, Path(args.path), args.cxx, build_type=args.build_type,
                              timeout=args.timeout, log=None if args.json else print)
            emit(report, args.output, args.json)
            if not args.json:
                print(f"Artifact evaluation: {report['status']}")
            return report["exit_code"]
        if args.command == "features":
            report = search_features(args.query, args.source)
            emit(report, args.output, args.json)
            if not args.json:
                for item in report["features"]:
                    print(f"{item['id']} (C++{item['standard']}): {item['title']}")
                    print(f"  {item['use_when']}\n  Caveat: {item['caveat']}\n  Source: {item['source_url']}")
                    if args.source:
                        print(item["source"])
            return 0 if report["features"] else 1
        if args.command == "doctor":
            report = doctor(args.cxx, args.require, args.timeout, full=not args.required_only)
            emit(report, args.output, args.json)
            if not args.json:
                show_doctor(report)
            return 0 if report["ok"] else 1
        if args.command == "compare":
            if len(args.cxx) < 2:
                raise ValueError("compare requires at least two --cxx compiler paths")
            reports, errors = [], []
            for compiler in args.cxx:
                try:
                    reports.append(doctor(compiler, args.require, args.timeout, full=not args.required_only))
                except ValueError as error:
                    errors.append({"compiler": compiler, "error": str(error)})
            ranked = rank(reports)
            recommended = ranked[0]["compiler"] if ranked and ranked[0]["ok"] else None
            result = {"schema_version": 1, "recommended": recommended, "ranking": ranked, "errors": errors}
            emit(result, args.output, args.json)
            if not args.json:
                for report in ranked:
                    show_doctor(report)
                for error in errors:
                    print(f"UNAVAILABLE {error['compiler']}: {error['error']}")
                print(f"Recommended for the requested profile: {recommended or 'none'}")
            return 0 if recommended else 1
        if args.command == "lint":
            report = lint(Path(args.path))
            if args.strict and report["findings"]:
                report["ok"] = False
            emit(report, args.output, args.json)
            if not args.json:
                for finding in report["findings"]:
                    print(f"{finding['path']}:{finding['line']}: {finding['severity']} {finding['rule']}: {finding['message']}")
                print(f"{report['files_scanned']} source files scanned; {len(report['findings'])} findings; {len(report['boundaries'])} explicit boundary files.")
                if not report["files_scanned"]:
                    print("No C++ files found; this is not a passing check.")
            return 0 if report["ok"] else 1
        if args.command == "init":
            init_project(Path(args.path), args.name, args.require)
            if args.agent:
                install_skill(Path(args.path), args.agent)
            print(f"Created {Path(args.path).resolve()}. Run cppe.py verify <project> --cxx /path/to/g++.")
            return 0
        if args.command == "install":
            print(f"Installed {install_skill(Path(args.project), args.agent)}")
            return 0
        if args.command == "verify":
            report = verify(Path(args.path), args.cxx, args.build_type, sanitize=args.sanitize,
                            build_dir=Path(args.build_dir) if args.build_dir else None,
                            timeout=args.timeout, log=None if args.json else print)
            emit(report, args.output, args.json)
            if not args.json:
                print(f"Evidence: {Path(report['build_dir']) / 'verification.json'}")
            return report["exit_code"]
    except (ValueError, OSError, tomllib.TOMLDecodeError) as error:
        print(f"cppe: {error}", file=sys.stderr)
        return 2
    return 2

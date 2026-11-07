"""Command-line interface shared by the repository and installed agent skill."""
import argparse
import json
from pathlib import Path
import sys
import tomllib

from . import __version__
from .lint import lint
from .probes import FEATURES, doctor, rank
from .process import run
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
        command.add_argument("--timeout", type=int, default=180, help="Timeout per subprocess in seconds")
        command.add_argument("--json", action="store_true")
        command.add_argument("--output", help="Save the evidence as JSON")
    command = commands.add_parser("lint", help="Check module/preprocessor policy (lexical, not semantic)")
    command.add_argument("path", nargs="?", default=".")
    command.add_argument("--strict", action="store_true", help="Fail on warnings as well as errors")
    command.add_argument("--json", action="store_true")
    command.add_argument("--output")
    command = commands.add_parser("init", help="Create a C++26 module project in an empty directory")
    command.add_argument("path")
    command.add_argument("--name", required=True)
    command.add_argument("--require", action="append", choices=sorted(FEATURES), default=[])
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
    args = parser.parse_args(argv)
    try:
        if hasattr(args, "timeout") and args.timeout <= 0:
            raise ValueError("--timeout must be positive")
        if args.command == "doctor":
            report = doctor(args.cxx, args.require, args.timeout)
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
                    reports.append(doctor(compiler, args.require, args.timeout))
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
            print(f"Created {Path(args.path).resolve()}. Run cppe.py verify <project> --cxx /path/to/g++.")
            return 0
        if args.command == "install":
            print(f"Installed {install_skill(Path(args.project), args.agent)}")
            return 0
        if args.command == "verify":
            root = Path(args.path).resolve()
            report = lint(root)
            if not report["ok"] or report["findings"]:
                for finding in report["findings"]:
                    print(f"{finding['path']}:{finding['line']}: {finding['rule']}: {finding['message']}")
                raise ValueError("Strict source policy failed (or no sources found). Run lint for details.")
            config_path = root / "cppe.toml"
            config = tomllib.loads(config_path.read_text(encoding="utf-8")) if config_path.exists() else {}
            required = config.get("toolchain", {}).get("required_features", [])
            if not isinstance(required, list) or any(not isinstance(f, str) or f not in FEATURES for f in required):
                raise ValueError("toolchain.required_features must contain known feature names; see doctor --help")
            probe = doctor(args.cxx, required, args.timeout)
            show_doctor(probe)
            suffix = args.build_type.lower() + ("-sanitize" if args.sanitize else "")
            build = Path(args.build_dir).resolve() if args.build_dir else root / "build" / suffix
            build.mkdir(parents=True, exist_ok=True)
            if not probe["ok"]:
                (build / "capabilities.json").write_text(json.dumps(probe, indent=2) + "\n", encoding="utf-8")
                raise ValueError(f"Required capabilities are missing. See {build / 'capabilities.json'}")
            # Match code generation flags across all project module producers/consumers.
            flags = sorted({flag for f in required for flag in FEATURES[f][0]})
            profile = {key: probe[key] for key in ("compiler", "identity", "version", "target")}
            profile.update(flags=flags, sanitize=args.sanitize, build_type=args.build_type, source=str(root))
            profile_path = build / "cppe-profile.json"
            if profile_path.exists() and json.loads(profile_path.read_text(encoding="utf-8")) != profile:
                raise ValueError("Build profile changed. Choose a fresh --build-dir rather than reusing compiler/module artifacts.")
            profile_path.write_text(json.dumps(profile, indent=2) + "\n", encoding="utf-8")
            (build / "capabilities.json").write_text(json.dumps(probe, indent=2) + "\n", encoding="utf-8")
            sequence = [
                ["cmake", "-S", str(root), "-B", str(build), "-G", "Ninja",
                 f"-DCMAKE_CXX_COMPILER={probe['compiler']}", f"-DCMAKE_BUILD_TYPE={args.build_type}",
                 "-DCPPE_FEATURE_FLAGS=" + ";".join(flags),
                 "-DCPPE_SANITIZE=" + ("ON" if args.sanitize else "OFF")],
                ["cmake", "--build", str(build), "--parallel", "2"],
                ["ctest", "--test-dir", str(build), "--output-on-failure", "--no-tests=error"],
            ]
            for command in sequence:
                print("Running:", command, flush=True)
                step = run(command, root, args.timeout)
                print(step["output"], end="" if step["output"].endswith("\n") else "\n")
                if step["returncode"]:
                    return 1
            return 0
    except (ValueError, OSError, tomllib.TOMLDecodeError) as error:
        print(f"cppe: {error}", file=sys.stderr)
        return 2
    return 2

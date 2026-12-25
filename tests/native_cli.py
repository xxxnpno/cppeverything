"""Drive the compiled distribution from the integration suites without importing its implementation."""
import json
import os
from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
SKILL = ROOT / "skills/cpp26"
BINARY = "cppe.exe" if os.name == "nt" else "cppe"
CLI = Path(os.environ.get("CPPE_CLI", ROOT / "build/native/bin" / BINARY)).resolve()
requires_native = unittest.skipUnless(CLI.is_file(), "Build native cppe first or set CPPE_CLI")


def launcher(script, *args):
    return subprocess.run([sys.executable, str(script), *map(str, args)], capture_output=True, text=True,
                          timeout=60, env=dict(os.environ, CPPE_CLI=str(CLI)))


def command(*args, skill=SKILL, binary=CLI):
    return [str(binary), "--skill-root", str(skill), "--python", sys.executable, *map(str, args)]


def invoke(*args, as_json=True, expected=None, timeout=900):
    result = subprocess.run(command(*args), capture_output=True, timeout=timeout)
    if expected is not None and result.returncode != expected:
        raise AssertionError((args, result.returncode, result.stdout[-1500:], result.stderr[-1500:]))
    if not as_json:
        return result.stdout.decode("utf-8")
    try:
        report = json.loads(result.stdout)
    except ValueError as error:
        raise AssertionError((args, result.returncode, result.stdout[:1000], result.stderr[-1500:])) from error
    if isinstance(report, dict) and report.get("exit_code", 0) != result.returncode:
        raise AssertionError(("status mismatch", args, result.returncode, report.get("exit_code")))
    return report


def doctor(compiler, required):
    return invoke("doctor", "--json", "--cxx", compiler, *(arg for item in required for arg in ("--require", item)))


def init_project(destination, name, features):
    invoke("init", destination, "--name", name, *(arg for name in features for arg in ("--require", name)),
           expected=0, as_json=False)


def verify(project, compiler, mode, *, sanitize=False, build_dir=None, log=None):
    args = ["verify", project, "--json", "--cxx", compiler, "--build-type", mode]
    if sanitize:
        args.append("--sanitize")
    if build_dir:
        args.extend(["--build-dir", build_dir])
    report = invoke(*args)
    if log:
        for stage in report["stages"]:
            log(f"{stage['name']}: {stage['status']}")
            if stage["status"] == "failed":
                log(stage["details"])
    return report


def ledger_example(project, library=False):
    return invoke("port", "example", project, *(["--library"] if library else []), expected=0)


def run_port(manifest, *, benchmark=False, runs=7, warmup=1, candidate=None):
    args = ["port", "bench" if benchmark else "check", manifest, "--json"]
    if benchmark:
        args.extend(["--runs", runs, "--warmup", warmup])
    if candidate:
        args.extend(["--candidate", candidate])
    return invoke(*args)


def prepare(task, project):
    return invoke("eval", "prepare", task, project, "--json", expected=0)


def evaluate(task, project, compiler, build_type="Release", *, sanitize=False):
    args = ["eval", "grade", task, project, "--json", "--cxx", compiler, "--build-type", build_type]
    if sanitize:
        args.append("--sanitize")
    return invoke(*args)

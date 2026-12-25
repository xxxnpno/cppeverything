"""Differential CLI contracts and paired end-to-end measurements, without a shell."""
import base64
from dataclasses import dataclass
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import statistics
import sys

from .execution import Observation, observe

MAX_INPUT = 64 * 1024 * 1024


def file_hash(path: Path) -> str:
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def _object(value, allowed, required, where):
    if not isinstance(value, dict):
        raise ValueError(f"{where} must be an object")
    if unknown := value.keys() - allowed:
        raise ValueError(f"Unknown {where} fields: {sorted(unknown)}")
    if missing := required - value.keys():
        raise ValueError(f"Missing {where} fields: {sorted(missing)}")


def _strings(value, where, *, nonempty=False):
    if not isinstance(value, list) or any(not isinstance(item, str) or "\0" in item for item in value):
        raise ValueError(f"{where} must be an array of strings without NUL characters")
    if nonempty and (not value or not value[0]):
        raise ValueError(f"{where} must include an executable")
    return value


def _bytes(value, stem, root, *, allow_file=False):
    keys = [key for key in (stem, stem + "_base64", stem + "_file") if key in value]
    if len(keys) > 1:
        raise ValueError(f"Choose only one {stem} representation")
    if not keys:
        return None
    key = keys[0]
    text = value[key]
    if not isinstance(text, str):
        raise ValueError(f"{key} must be a string")
    if key.endswith("_file"):
        if not allow_file:
            raise ValueError(f"{key} is not supported here")
        path = root / text
        if path.stat().st_size > MAX_INPUT:
            raise ValueError(f"{key} exceeds the 64 MiB input limit")
        data = path.read_bytes()
    elif key.endswith("_base64"):
        try:
            data = base64.b64decode(text, validate=True)
        except ValueError as error:
            raise ValueError(f"Invalid base64 in {key}") from error
    else:
        data = text.encode("utf-8")
    if len(data) > MAX_INPUT:
        raise ValueError(f"{key} exceeds the 64 MiB input limit")
    return data


def _unique_pairs(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"Duplicate JSON field: {key}")
        result[key] = value
    return result


@dataclass
class Command:
    argv: list[str]
    cwd: Path
    env: dict
    artifacts: list[Path]
    declared_env: dict


@dataclass
class Case:
    name: str
    args: list[str]
    stdin: bytes
    expected: dict
    benchmark: bool


def _executable(value, cwd, env):
    if "/" in value or "\\" in value:
        paths = [cwd / value]
    else:
        directories = [cwd / item for item in os.get_exec_path(env)]
        if os.name == "nt":
            directories.insert(0, cwd)
        paths = [directory / value for directory in directories]
    extensions = [""]
    if os.name == "nt" and not Path(value).suffix:
        extensions += [extension.lower() for extension in env.get("PATHEXT", ".COM;.EXE;.BAT;.CMD").split(";") if extension]
    for path in paths:
        for extension in extensions:
            candidate = Path(str(path) + extension)
            if candidate.is_file() and os.access(candidate, os.X_OK):
                return Path(os.path.abspath(candidate))
    return Path(os.path.abspath(cwd / value))


def load_manifest(path: Path):
    path = path.resolve()
    root = path.parent
    raw = path.read_bytes()
    data = json.loads(raw.decode("utf-8"), object_pairs_hook=_unique_pairs)
    _object(data, {"schema_version", "name", "description", "reference", "candidate", "cases",
                   "timeout_seconds", "output_limit_bytes"},
            {"schema_version", "name", "reference", "candidate", "cases"}, "manifest")
    if type(data["schema_version"]) is not int or data["schema_version"] != 1:
        raise ValueError("Unsupported port manifest schema_version")
    if not isinstance(data["name"], str) or not data["name"].strip():
        raise ValueError("Manifest name must be a nonempty string")
    if "description" in data and not isinstance(data["description"], str):
        raise ValueError("Manifest description must be a string")
    timeout = data.get("timeout_seconds", 10)
    limit = data.get("output_limit_bytes", 8 * 1024 * 1024)
    if type(timeout) not in (int, float) or not math.isfinite(timeout) or timeout <= 0:
        raise ValueError("timeout_seconds must be finite and positive")
    if type(limit) is not int or limit <= 0:
        raise ValueError("output_limit_bytes must be a positive integer")

    def expand(text):
        return text.replace("{root}", str(root)).replace("{python}", sys.executable)

    commands = {}
    for actor in ("reference", "candidate"):
        record = data[actor]
        _object(record, {"argv", "cwd", "env", "artifacts"}, {"argv"}, actor)
        argv = [expand(arg) for arg in _strings(record["argv"], actor + ".argv", nonempty=True)]
        cwd = record.get("cwd", ".")
        if not isinstance(cwd, str):
            raise ValueError(f"{actor}.cwd must be a string")
        cwd = (root / expand(cwd)).resolve()
        if not cwd.is_dir():
            raise ValueError(f"Command directory does not exist: {cwd}")
        overrides = record.get("env", {})
        if (not isinstance(overrides, dict) or
                any(not isinstance(key, str) or not key or "=" in key or "\0" in key or
                    not isinstance(value, str) or "\0" in value for key, value in overrides.items())):
            raise ValueError(f"{actor}.env must map valid environment names to strings")
        normalized = {key.upper() if os.name == "nt" else key: value for key, value in overrides.items()}
        env = dict(os.environ, **normalized)
        resolved = _executable(argv[0], cwd, env)
        argv[0] = str(resolved)
        artifacts = [Path(os.path.abspath(root / expand(item))) for item in
                     _strings(record.get("artifacts", []), actor + ".artifacts")]
        for artifact in artifacts:
            if not artifact.is_file():
                raise ValueError(f"Declared artifact does not exist: {artifact}")
        commands[actor] = Command(argv, cwd, env, [resolved, *artifacts], overrides)
    cases = []
    if not isinstance(data["cases"], list) or not data["cases"]:
        raise ValueError("cases must be a nonempty array")
    seen = set()
    for item in data["cases"]:
        _object(item, {"id", "args", "stdin", "stdin_base64", "stdin_file", "expect", "benchmark"},
                {"id", "expect"}, "case")
        name = item["id"]
        if not isinstance(name, str) or not name or name in seen:
            raise ValueError("Case ids must be unique nonempty strings")
        seen.add(name)
        expected = item["expect"]
        _object(expected, {"returncode", "stdout", "stdout_base64", "stderr", "stderr_base64"},
                {"returncode"}, "expect")
        if type(expected["returncode"]) is not int or not 0 <= expected["returncode"] <= 255:
            raise ValueError("Expected returncode must be an integer in 0..255, never a crash signal")
        if type(item.get("benchmark", False)) is not bool:
            raise ValueError("benchmark must be a boolean")
        cases.append(Case(name, _strings(item.get("args", []), "case.args"),
                          _bytes(item, "stdin", root, allow_file=True) or b"",
                          {"returncode": expected["returncode"],
                           "stdout": _bytes(expected, "stdout", root),
                           "stderr": _bytes(expected, "stderr", root)}, item.get("benchmark", False)))
    return data["name"], commands, cases, timeout, limit, hashlib.sha256(raw).hexdigest()


def _stream(data):
    return {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
            "preview_base64": base64.b64encode(data[:256]).decode("ascii")}


def _record(observation):
    return {"returncode": observation.returncode, "seconds": observation.seconds,
            "failure": observation.failure, "detail": observation.detail,
            "stdout": _stream(observation.stdout), "stderr": _stream(observation.stderr)}


def _matches_expected(observation, expected):
    return (observation.failure is None and observation.returncode == expected["returncode"] and
            all(expected[stream] is None or getattr(observation, stream) == expected[stream]
                for stream in ("stdout", "stderr")))


def _snapshot(commands):
    result = {}
    for command in commands.values():
        for path in command.artifacts:
            try:
                result[str(path)] = file_hash(path) if path.is_file() else None
            except OSError as error:
                result[str(path)] = {"error": str(error)}
    return result


def _statistics(samples):
    average = statistics.mean(samples)
    deviation = statistics.stdev(samples) if len(samples) > 1 else 0
    return {"samples_seconds": samples, "median_seconds": statistics.median(samples),
            "mean_seconds": average, "stdev_seconds": deviation,
            "coefficient_of_variation": deviation / average if average else None,
            "min_seconds": min(samples), "max_seconds": max(samples)}


def run_port(path: Path, *, benchmark=False, runs=7, warmup=1, candidate: str | None = None, log=None) -> dict:
    if type(runs) is not int or not 3 <= runs <= 1000 or type(warmup) is not int or not 0 <= warmup <= 1000:
        raise ValueError("Benchmark runs must be 3..1000 and warmup must be 0..1000")
    path = path.resolve()
    name, commands, cases, timeout, limit, manifest_hash = load_manifest(path)
    if candidate:
        replacement = Path(os.path.abspath(candidate))
        commands["candidate"].argv[0] = str(replacement)
        commands["candidate"].artifacts[0] = replacement
    if benchmark and not any(case.benchmark for case in cases):
        raise ValueError("No case has benchmark: true; select representative workloads explicitly")
    before = _snapshot(commands)
    report = {"schema_version": 1, "kind": "port-benchmark" if benchmark else "port-check",
              "name": name, "timestamp_utc": datetime.now(timezone.utc).isoformat(),
              "manifest": str(path), "manifest_sha256": manifest_hash, "ok": False,
              "status": "failed", "exit_code": 1, "cases": [], "benchmarks": [],
              "environment": {"platform": platform.platform(), "machine": platform.machine(),
                              "processor": platform.processor(), "python": sys.version,
                              "logical_cpus": os.cpu_count()},
              "scope": "Exact stdout/stderr bytes and exit status; no filesystem/network side-effect equivalence",
              "measurement": "End-to-end process wall time including startup, pipe I/O and capture; no overhead subtraction",
              "limits": {"timeout_seconds": timeout, "output_limit_bytes": limit},
              "artifacts_before": before,
              "commands": {actor: {"argv": command.argv, "cwd": str(command.cwd),
                                    "environment_override_names": sorted(command.declared_env),
                                    "environment_overrides_sha256": hashlib.sha256(json.dumps(
                                        command.declared_env, sort_keys=True).encode()).hexdigest()}
                           for actor, command in commands.items()}}

    def execute(actor, case):
        command = commands[actor]
        return observe(command.argv + case.args, command.cwd, case.stdin,
                       timeout=timeout, output_limit=limit, env=command.env)

    golden = {}
    for case in cases:
        reference = execute("reference", case)
        row = {"id": case.name, "stdin": _stream(case.stdin), "args": case.args,
               "expected": {key: _stream(value) if isinstance(value, bytes) else value
                            for key, value in case.expected.items()},
               "reference": _record(reference), "candidate": None,
               "status": "reference-error", "differences": []}
        if not _matches_expected(reference, case.expected):
            row["differences"] = [key for key, value in case.expected.items()
                                  if value is not None and getattr(reference, key) != value]
            if reference.failure:
                row["differences"].append(reference.failure)
            report["exit_code"] = 2
        else:
            candidate = execute("candidate", case)
            row["candidate"] = _record(candidate)
            row["differences"] = [key for key in ("returncode", "stdout", "stderr")
                                  if getattr(reference, key) != getattr(candidate, key)]
            if candidate.failure:
                row["differences"].append(candidate.failure)
                if candidate.failure == "launch":
                    report["exit_code"] = 2
            row["status"] = "passed" if candidate.same_result(reference) else "mismatch"
            golden[case.name] = reference
        report["cases"].append(row)
        if log:
            log(f"{case.name}: {row['status']}")
    checks_ok = all(row["status"] == "passed" for row in report["cases"])
    measurements_ok = True
    if benchmark and checks_ok:
        report["schedule"] = {"runs": runs, "warmup": warmup,
                              "order": "reference/candidate on even iterations, candidate/reference on odd iterations"}
        for case in (case for case in cases if case.benchmark):
            samples = {"reference": [], "candidate": []}
            row = {"id": case.name, "status": "passed", "observations": []}
            for phase, count in (("warmup", warmup), ("measured", runs)):
                for iteration in range(count):
                    order = ("reference", "candidate") if iteration % 2 == 0 else ("candidate", "reference")
                    for actor in order:
                        observed = execute(actor, case)
                        row["observations"].append({"phase": phase, "iteration": iteration,
                                                    "actor": actor, **_record(observed)})
                        if not observed.same_result(golden[case.name]):
                            row["status"] = "unstable-or-failed"
                            measurements_ok = False
                            if actor == "reference" or observed.failure == "launch":
                                report["exit_code"] = 2
                            break
                        if phase == "measured":
                            samples[actor].append(observed.seconds)
                    if not measurements_ok:
                        break
                if not measurements_ok:
                    break
            if row["status"] == "passed":
                row["reference"] = _statistics(samples["reference"])
                row["candidate"] = _statistics(samples["candidate"])
                row["reference_over_candidate_median_ratio"] = (
                    statistics.median(samples["reference"]) / statistics.median(samples["candidate"]))
                row["paired_ratios"] = [reference / candidate for reference, candidate in
                                        zip(samples["reference"], samples["candidate"])]
            report["benchmarks"].append(row)
            if log:
                log(f"benchmark {case.name}: {row['status']}")
            if not measurements_ok:
                break
    after = _snapshot(commands)
    report["artifacts_after"] = after
    try:
        current_manifest_hash = file_hash(path)
    except OSError:
        current_manifest_hash = None
    report["artifacts_unchanged"] = before == after and manifest_hash == current_manifest_hash
    if not report["artifacts_unchanged"] or report["exit_code"] == 2:
        report.update(status="blocked", exit_code=2)
    elif checks_ok and measurements_ok:
        report.update(ok=True, status="passed", exit_code=0)
    report["benchmark_status"] = (report["status"] if benchmark and checks_ok else
                                  "skipped" if benchmark else "not-requested")
    if benchmark and not report["ok"]:
        for row in report["benchmarks"]:
            row.pop("reference_over_candidate_median_ratio", None)
            row.pop("paired_ratios", None)
    return report

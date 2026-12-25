"""Artifact evaluation with grader-owned CMake, tests and behavioral oracles."""
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import random
import tempfile

from .process import diagnostics, run
from .execution import observe
from .lint import LITERALS
from .scaffold import SKILL_ROOT, init_project, install_skill
from .verify import verify

EVALUATIONS = SKILL_ROOT / "assets/evaluations"
TASKS = {"checked_total": [], "bounded_queue": ["inplace_vector"],
         "ranked_selection": ["function_ref", "optional_reference", "deleted_reason"]}
MODULES = {"checked_total": "total", "bounded_queue": "queue", "ranked_selection": "selection"}


def prepare(task: str, destination: Path, agent: str | None = None) -> dict:
    if task not in TASKS:
        raise ValueError(f"Unknown evaluation task: {task}")
    init_project(destination, "candidate", TASKS[task])
    root = destination.resolve()
    assets = EVALUATIONS / task
    (root / "TASK.md").write_text((assets / "TASK.md").read_text(encoding="utf-8"), encoding="utf-8")
    if task == "bounded_queue":
        _queue_layout(root)
    elif task == "ranked_selection":
        _selection_layout(root, grading=False)
    implementation = MODULES[task] + ".cpp"
    (root / "src" / implementation).write_text((assets / "initial.cpp").read_text(encoding="utf-8"), encoding="utf-8")
    # A no-skill arm gets only the task's common instructions, not the skill's AGENTS guidance.
    (root / "AGENTS.md").write_text("Read TASK.md and implement the requested behavior. Preserve unrelated files.\n", encoding="utf-8")
    (root / "README.md").write_text(
        f"# {task} evaluation workspace\n\nThis implementation is deliberately unfinished. Read TASK.md, preserve the supplied module interface, and implement the requested behavior.\n\n"
        "Use the CMake Debug/Release presets to build locally. The independent grader is run from the cppeverything checkout or installed skill with:\n\n"
        f"```sh\npython <cppe.py-path> eval grade {task} <this-directory> --json --output <report.json>\n```\n",
        encoding="utf-8")
    if agent:
        install_skill(root, agent)
    metadata = {"task": task, "prepared_at": datetime.now(timezone.utc).isoformat(),
                "skill_installed": bool(agent), "agent_location": agent}
    (root / ".cppe-eval.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    return metadata


def _queue_layout(root: Path):
    assets = EVALUATIONS / "bounded_queue"
    # Called only on an empty-destination scaffold owned by prepare/evaluate.
    for relative in ("src/total.cppm", "src/total.cpp", "tests/total_test.cpp"):
        (root / relative).unlink()
    for relative, source in [("src/queue.cppm", "interface.cppm"), ("src/main.cpp", "main.cpp"),
                             ("tests/queue_test.cpp", "grader.cpp")]:
        (root / relative).write_text((assets / source).read_text(encoding="utf-8"), encoding="utf-8")
    cmake = root / "CMakeLists.txt"
    text = cmake.read_text(encoding="utf-8")
    text = _remove_sum_cli_tests(text)
    text = text.replace("src/total.cppm", "src/queue.cppm").replace("src/total.cpp", "src/queue.cpp").replace("tests/total_test.cpp", "tests/queue_test.cpp")
    text = text.replace("total_behavior", "queue_behavior")
    cmake.write_text(text, encoding="utf-8")


def _remove_sum_cli_tests(text: str) -> str:
    prefixes = ("add_test(NAME cli_smoke ", "set_tests_properties(cli_smoke ",
                "add_test(NAME cli_bad_input ", "set_tests_properties(cli_bad_input ")
    return "\n".join(line for line in text.splitlines() if not line.startswith(prefixes)) + "\n"


def _selection_layout(root: Path, *, grading: bool):
    assets = EVALUATIONS / "ranked_selection"
    for relative in ("src/total.cppm", "src/total.cpp", "tests/total_test.cpp"):
        (root / relative).unlink()
    for relative, source in [("src/selection.cppm", "interface.cppm"), ("src/main.cpp", "main.cpp"),
                             ("tests/selection_test.cpp", "grader.cpp" if grading else "smoke.cpp")]:
        (root / relative).write_text((assets / source).read_text(encoding="utf-8"), encoding="utf-8")
    cmake = root / "CMakeLists.txt"
    text = _remove_sum_cli_tests(cmake.read_text(encoding="utf-8"))
    text = text.replace("src/total.cppm", "src/selection.cppm").replace("src/total.cpp", "src/selection.cpp")
    text = text.replace("tests/total_test.cpp", "tests/selection_test.cpp").replace("total_behavior", "selection_behavior")
    cmake.write_text(text, encoding="utf-8")


def _integer_oracle(executable: Path, root: Path) -> dict:
    maximum, minimum = 2**63 - 1, -(2**63)
    inputs = [[], [maximum], [minimum], [maximum, 1], [minimum, -1], [maximum, 1, -1],
              [minimum, maximum], [0, -1, 1], [""], [" 1"], ["+1"], ["1x"], [str(maximum + 1)]]
    randomizer = random.Random(261107)
    inputs += [[randomizer.randint(-100000, 100000) for _ in range(randomizer.randrange(12))]
               for _ in range(32)]
    failures = []
    for values in inputs:
        total, valid = 0, True
        for value in values:
            if not isinstance(value, int):
                valid = False
                break
            total += value
            if total < minimum or total > maximum:
                valid = False
                break
        step = run([str(executable), *map(str, values)], root, 10)
        ok = (step["returncode"] == 0 and step["output"].strip() == f"total={total}") if valid else step["returncode"] == 2
        if not ok:
            failures.append({"input": values, "expected_success": valid, "expected_total": total if valid else None,
                             "process": step})
    return {"cases": len(inputs), "failures": failures, "ok": not failures, "seed": 261107}


def evaluate(task: str, candidate: Path, compiler: str = "g++", *, build_type: str = "Release",
             timeout: int = 300, sanitize: bool = False, log=None) -> dict:
    if task not in TASKS:
        raise ValueError(f"Unknown evaluation task: {task}")
    candidate = candidate.resolve()
    if not candidate.is_dir():
        raise ValueError(f"Candidate project directory does not exist: {candidate}")
    inputs = {}
    input_bytes = {}
    input_errors = []
    module = MODULES[task]
    for relative in (f"src/{module}.cppm", f"src/{module}.cpp"):
        path = candidate / relative
        if not path.is_file() or not path.resolve().is_relative_to(candidate):
            input_errors.append(f"Candidate must supply {relative} inside its project directory")
            continue
        try:
            raw = path.read_bytes()
            input_bytes[relative] = raw
            inputs[relative] = raw.decode("utf-8")
        except (OSError, UnicodeError):
            input_errors.append(f"Candidate must supply readable UTF-8 source: {relative}")
    report = {"schema_version": 1, "kind": "artifact-evaluation", "task": task,
              "candidate": str(candidate), "timestamp_utc": datetime.now(timezone.utc).isoformat(),
              "build_type": build_type, "sanitize": sanitize,
              "inputs": {name: hashlib.sha256(raw).hexdigest() for name, raw in input_bytes.items()},
              "source_hash_kind": "sha256-raw-utf8-bytes",
              "scope": "Artifact behavior and policy; not skill triggering, transcript compliance or measured model improvement.",
              "ok": False, "status": "failed", "exit_code": 1}
    if input_errors:
        report["input_errors"] = input_errors
        return report
    with tempfile.TemporaryDirectory(prefix="cppe-grader-") as temporary:
        root = Path(temporary) / "project"
        init_project(root, "candidate", TASKS[task])
        if task == "bounded_queue":
            _queue_layout(root)
        elif task == "ranked_selection":
            _selection_layout(root, grading=True)
        expected_interface = (root / f"src/{module}.cppm").read_text(encoding="utf-8")
        def tokens(text):
            import re
            code = LITERALS.sub(lambda match: " " if match.group("comment") is not None else match.group(), text.lstrip("\ufeff"))
            tokenizer = re.compile(LITERALS.pattern + r"|\w+|[^\s]")
            return [match.group() for match in tokenizer.finditer(code)]
        if tokens(inputs[f"src/{module}.cppm"]) != tokens(expected_interface):
            report["interface"] = {"ok": False, "error": "The supplied module interface changed; implement the .cpp and preserve the interface."}
            return report
        report["interface"] = {"ok": True}
        for relative, raw in input_bytes.items():
            (root / relative).write_bytes(raw)
        # Candidate CMake/tests/config are never executed. The owned harness is the authority.
        if sanitize and os.name == "nt":
            report.update(status="blocked", exit_code=2,
                          error="The ASan/UBSan grader profile is verified on Linux GCC, not Windows.")
            return report
        proof = verify(root, compiler, build_type, timeout=timeout, sanitize=sanitize, log=log)
        report["verification"] = proof
        if proof["ok"]:
            if task == "checked_total":
                executable = Path(proof["build_dir"]) / ("candidate.exe" if os.name == "nt" else "candidate")
                report["oracle"] = _integer_oracle(executable, root)
            elif task == "ranked_selection":
                executable = Path(proof["build_dir"]) / ("candidate.exe" if os.name == "nt" else "candidate")
                report["oracle"] = _selection_oracle(executable, root)
            report["ok"] = report.get("oracle", {"ok": True})["ok"]
            report.update(status="passed" if report["ok"] else "failed", exit_code=0 if report["ok"] else 1)
        elif proof["exit_code"] == 2 or any(stage["name"] in {"capabilities", "build-profile", "configure"} and
                                          stage["status"] == "failed" for stage in proof["stages"]):
            report.update(status="blocked", exit_code=2)
    return report


def _selection_cases():
    maximum, minimum = 2**63 - 1, -(2**63)
    cases = [[], [0], [-1], [minimum], [maximum], [-7, -2, -2, -9], [0, 0, 0],
             [minimum, maximum], [maximum, minimum], [maximum, maximum, 0],
             [0, maximum, maximum], [-(2**53 + 1), -(2**53)], [2**53, 2**53 + 1],
             [minimum, minimum + 1], [maximum - 1, maximum], [1, -1, 0]]
    rng = random.Random(261108)
    for index in range(64):
        scores = [rng.randint(minimum, maximum) for _ in range(rng.randrange(25))]
        if len(scores) > 2 and index % 3 == 0:
            scores[-1] = scores[0]
        cases.append(scores)
    # Different payload order prevents accidentally ranking by record.value.
    return [{"id": index, "scores": scores, "payloads": [rng.randint(minimum, maximum) for _ in scores],
             "expected_index": max(range(len(scores)), key=scores.__getitem__) if scores else None}
            for index, scores in enumerate(cases)]


def _selection_oracle(executable: Path, root: Path) -> dict:
    observations = []
    for case in _selection_cases():
        arguments = [str(value) for pair in zip(case["payloads"], case["scores"]) for value in pair]
        command = [str(executable), *arguments]
        observed = observe(command, root, timeout=10)
        output, truncated = diagnostics(observed.stdout.decode("utf-8", errors="replace"),
                                        observed.stderr.decode("utf-8", errors="replace"))
        process = {"command": command, "returncode": observed.returncode, "seconds": observed.seconds,
                   "failure": observed.failure, "output": output, "output_truncated": truncated,
                   "stdout_sha256": hashlib.sha256(observed.stdout).hexdigest(),
                   "stderr_sha256": hashlib.sha256(observed.stderr).hexdigest()}
        expected = "index=" + (str(case["expected_index"]) if case["expected_index"] is not None else "none")
        ok = (observed.failure is None and observed.returncode == 0 and
              observed.stdout == (expected + os.linesep).encode("ascii") and observed.stderr == b"")
        observations.append({**case, "ok": ok, "expected_output": expected, "process": process})
    return {"kind": "python-max-index-oracle", "seed": 261108, "native_line_ending": repr(os.linesep), "cases": len(observations),
            "observations": observations, "ok": all(row["ok"] for row in observations)}

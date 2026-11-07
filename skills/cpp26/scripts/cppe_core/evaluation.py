"""Artifact evaluation with grader-owned CMake, tests and behavioral oracles."""
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import random
import tempfile

from .process import run
from .lint import LITERALS
from .scaffold import SKILL_ROOT, init_project, install_skill
from .verify import verify

EVALUATIONS = SKILL_ROOT / "assets/evaluations"
TASKS = {"checked_total": [], "bounded_queue": ["inplace_vector"]}


def prepare(task: str, destination: Path, agent: str | None = None) -> dict:
    if task not in TASKS:
        raise ValueError(f"Unknown evaluation task: {task}")
    init_project(destination, "candidate", TASKS[task])
    root = destination.resolve()
    assets = EVALUATIONS / task
    (root / "TASK.md").write_text((assets / "TASK.md").read_text(encoding="utf-8"), encoding="utf-8")
    if task == "bounded_queue":
        _queue_layout(root)
    implementation = "queue.cpp" if task == "bounded_queue" else "total.cpp"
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
    text = text[:text.index("add_test(NAME cli_smoke")]
    text = text.replace("src/total.cppm", "src/queue.cppm").replace("src/total.cpp", "src/queue.cpp").replace("tests/total_test.cpp", "tests/queue_test.cpp")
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
             timeout: int = 300, log=None) -> dict:
    if task not in TASKS:
        raise ValueError(f"Unknown evaluation task: {task}")
    candidate = candidate.resolve()
    inputs = {}
    module = "queue" if task == "bounded_queue" else "total"
    for relative in (f"src/{module}.cppm", f"src/{module}.cpp"):
        path = candidate / relative
        if not path.is_file() or not path.resolve().is_relative_to(candidate):
            raise ValueError(f"Candidate must supply {relative} inside its project directory")
        inputs[relative] = path.read_text(encoding="utf-8")
    report = {"schema_version": 1, "kind": "artifact-evaluation", "task": task,
              "candidate": str(candidate), "timestamp_utc": datetime.now(timezone.utc).isoformat(),
              "inputs": {name: hashlib.sha256(text.encode()).hexdigest() for name, text in inputs.items()},
              "scope": "Artifact behavior and policy; not skill triggering, transcript compliance or measured model improvement.",
              "ok": False, "status": "failed", "exit_code": 1}
    with tempfile.TemporaryDirectory(prefix="cppe-grader-") as temporary:
        root = Path(temporary) / "project"
        init_project(root, "candidate", TASKS[task])
        if task == "bounded_queue":
            _queue_layout(root)
        expected_interface = (root / f"src/{module}.cppm").read_text(encoding="utf-8")
        def tokens(text):
            import re
            code = LITERALS.sub(lambda match: " " if match.group("comment") is not None else match.group(), text)
            tokenizer = re.compile(LITERALS.pattern + r"|\w+|[^\s]")
            return [match.group() for match in tokenizer.finditer(code)]
        if tokens(inputs[f"src/{module}.cppm"]) != tokens(expected_interface):
            report["interface"] = {"ok": False, "error": "The supplied module interface changed; implement the .cpp and preserve the interface."}
            return report
        report["interface"] = {"ok": True}
        for relative, text in inputs.items():
            (root / relative).write_text(text, encoding="utf-8")
        # Candidate CMake/tests/config are never executed. The owned harness is the authority.
        proof = verify(root, compiler, build_type, timeout=timeout, log=log)
        report["verification"] = proof
        if proof["ok"]:
            if task == "checked_total":
                executable = Path(proof["build_dir"]) / ("candidate.exe" if os.name == "nt" else "candidate")
                report["oracle"] = _integer_oracle(executable, root)
            report["ok"] = report.get("oracle", {"ok": True})["ok"]
            report.update(status="passed" if report["ok"] else "failed", exit_code=0 if report["ok"] else 1)
        elif any(stage["name"] == "capabilities" and stage["status"] == "failed" for stage in proof["stages"]):
            report.update(status="blocked", exit_code=2)
    return report

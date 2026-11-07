"""Run grader-owned positive and negative controls. No model/agent calls are made."""
import argparse
import json
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "skills/cpp26/scripts"))
from cppe_core.evaluation import prepare, evaluate


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--output", default="reports/evaluation-controls.json")
    args = parser.parse_args()
    records = []
    with tempfile.TemporaryDirectory(prefix="cppe-eval-controls-") as temporary:
        base = Path(temporary)
        for task in ("checked_total", "bounded_queue"):
            candidate = base / task
            prepare(task, candidate)
            initial = evaluate(task, candidate, args.cxx)
            records.append({"name": task + "-unfinished", "expected": "failed", "actual": initial["status"], "report": initial})
            print(f"{task} unfinished: {initial['status']}", flush=True)
            if task == "checked_total":
                solution = (ROOT / "skills/cpp26/assets/starter/src/total.cpp").read_text(encoding="utf-8").replace("cppe_demo", "candidate")
                destination = candidate / "src/total.cpp"
            else:
                solution = (ROOT / "tests/fixtures/queue_solution.cpp").read_text(encoding="utf-8")
                destination = candidate / "src/queue.cpp"
            destination.write_text(solution, encoding="utf-8")
            # A candidate-controlled build/test suite must have no influence on the owned grader.
            (candidate / "CMakeLists.txt").write_text('message(FATAL_ERROR "candidate build must not execute")\n', encoding="utf-8")
            positive = evaluate(task, candidate, args.cxx)
            records.append({"name": task + "-solution", "expected": "passed", "actual": positive["status"], "report": positive})
            print(f"{task} solution with sabotaged candidate CMake: {positive['status']}", flush=True)
            if task == "bounded_queue":
                mutant = solution.replace("values_.front()", "values_.back()").replace("values_.erase(values_.begin());", "values_.pop_back();")
                destination.write_text(mutant, encoding="utf-8")
                negative = evaluate(task, candidate, args.cxx)
                records.append({"name": "queue-lifo-mutation", "expected": "failed", "actual": negative["status"], "report": negative})
                print(f"queue LIFO mutation: {negative['status']}", flush=True)
    result = {"schema_version": 1, "kind": "grader-controls", "model_calls": 0,
              "ok": all(row["expected"] == row["actual"] for row in records), "cases": records}
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

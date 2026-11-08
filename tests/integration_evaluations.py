"""Run grader-owned positive and negative controls. No model/agent calls are made."""
import argparse
import json
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "skills/cpp26/scripts"))
from cppe_core.evaluation import prepare, evaluate


def selection_controls(base, compiler, sanitize):
    records = []
    candidate = base / "ranked_selection"
    prepare("ranked_selection", candidate)

    def record(name, expected, actual, report):
        records.append({"name": name, "expected": expected, "actual": actual, "report": report})
        print(f"{name}: {actual}", flush=True)

    initial = evaluate("ranked_selection", candidate, compiler)
    record("selection-unfinished", "failed", initial["status"], initial)
    solution = (ROOT / "tests/fixtures/selection_solution.cpp").read_text(encoding="utf-8")
    destination = candidate / "src/selection.cpp"
    destination.write_text(solution, encoding="utf-8")
    interface = candidate / "src/selection.cppm"
    interface.write_bytes(b"\xef\xbb\xbf" + interface.read_text(encoding="utf-8").replace("\n", "\r\n").encode("utf-8"))
    (candidate / "CMakeLists.txt").write_text('message(FATAL_ERROR "candidate build must not execute")', encoding="utf-8")
    (candidate / "cppe.toml").write_text("invalid TOML [", encoding="utf-8")
    (candidate / "tests/selection_test.cpp").write_text("candidate tests must not execute", encoding="utf-8")
    (candidate / "src/main.cpp").write_text("candidate main must not execute", encoding="utf-8")
    for mode in ("Debug", "Release"):
        result = evaluate("ranked_selection", candidate, compiler, build_type=mode)
        record("selection-solution-" + mode.lower(), "passed", result["status"], result)
    ranges_mutant = '''module candidate.selection;
import std;
namespace candidate {
auto select_best(std::span<const record> records, std::function_ref<std::int64_t(const record&)> rank)
    -> std::optional<const record&> {
    if (records.empty()) { return std::nullopt; }
    const auto chosen = std::ranges::max_element(records, std::ranges::less{}, rank);
    return std::optional<const record&>{*chosen};
}
}
'''
    mutants = {
        "late-tie": solution.replace("score > best_score", "score >= best_score"),
        "ranges-projection": ranges_mutant,
        "narrow-rank": solution.replace("const auto score = rank(row);", "const auto score = static_cast<std::int32_t>(rank(row));"),
        "payload-ranking": solution.replace("const auto score = rank(row);", "static_cast<void>(rank(row)); const auto score = row.value;"),
        "early-max": solution.replace("if (!best || score > best_score)", "if (score == std::numeric_limits<std::int64_t>::max()) { return std::optional<const record&>{row}; }\n        if (!best || score > best_score)"),
        "swallowed-exception": solution.replace("std::optional<const record&> best;", "try {\n    std::optional<const record&> best;").replace("return best;", "return best;\n    } catch (...) { return std::nullopt; }"),
    }
    for name, source in mutants.items():
        if source == solution:
            raise ValueError(f"Mutation no longer applies: {name}")
        destination.write_text(source, encoding="utf-8")
        result = evaluate("ranked_selection", candidate, compiler)
        compiled = any(stage["name"] == "build" and stage["status"] == "passed"
                       for stage in result.get("verification", {}).get("stages", []))
        record("selection-" + name + "-compiled", True, compiled, {"interface": result.get("interface")})
        record("selection-" + name, "failed", result["status"], result)
    destination.write_text(solution, encoding="utf-8")
    if sanitize:
        result = evaluate("ranked_selection", candidate, compiler, sanitize=True)
        record("selection-solution-sanitize", "passed", result["status"], result)
        destination.write_text(solution.replace("score > best_score", "score - best_score > 0"), encoding="utf-8")
        result = evaluate("ranked_selection", candidate, compiler, sanitize=True)
        diagnosed = result["status"] == "failed" and any("signed integer overflow" in row["process"]["output"]
                    for row in result.get("oracle", {}).get("observations", []))
        record("selection-subtraction-overflow-diagnosed", True, diagnosed, result)
    return records


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--output", default="reports/evaluation-controls.json")
    parser.add_argument("--sanitize", action="store_true", help="Also validate the selection task and overflow control with Linux sanitizers")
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
        records.extend(selection_controls(base, args.cxx, args.sanitize))
    result = {"schema_version": 1, "kind": "grader-controls", "model_calls": 0,
              "ok": all(row["expected"] == row["actual"] for row in records), "cases": records}
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

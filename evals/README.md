# Agent behavior evaluation protocol

The tooling tests establish tool behavior. They do **not** measure whether a model
writes better C++ after installing this skill. No model quality score is claimed.

## Executable artifact tasks

```sh
python cppe.py eval list
python cppe.py eval prepare checked_total ../baseline
python cppe.py eval prepare checked_total ../with-skill --agent codex
# Run the same agent/model against each TASK.md in a clean environment.
python cppe.py eval grade checked_total ../baseline --json --output reports/baseline.json
python cppe.py eval grade checked_total ../with-skill --json --output reports/with-skill.json
```

`checked_total` freezes the module interface, checks parsing/error behavior,
overflowing prefixes and 45 fixed/repeatable oracle cases. `bounded_queue` freezes
the class representation and checks edge values plus 1,000 deterministic mixed
operations against a separate queue model. Each uses a fresh grader-controlled
CMake project and tests. A candidate cannot pass by changing its own test suite.
The interface may be reformatted or commented, but its token contract stays fixed.

The grader reports artifact behavior and selected policy. It does not infer that
the skill was loaded or that an explanation is truthful; inspect the actual trace
for those expectations. It does not run a model itself or spend model tokens.
`skills/cpp26/evals/evals.json` supplies prompt/expectation records in the common
skill-creator shape; prepare the initial workspace separately with the CLI.

## Test the grader before trusting its results

`python tests/integration_evaluations.py` runs zero-model controls: both unfinished
tasks must fail, both implemented solutions must pass even after sabotaging their
candidate CMake, and a FIFO-to-LIFO mutation must fail. CI uploads these controls
with source hashes and build/test reports. They are grader regression results,
not model benchmark scores.

## Paired model evaluation

Use `tasks.json` as a small public development suite, not a held-out benchmark.
For each task, run the same model/version, prompt, budget and initial workspace
twice: one without this skill and one with it. Keep compiler installations and
environment fixed; randomize run order. Record tool calls, produced diffs, complete
compiler diagnostics, commands and outputs. Use multiple runs when model variance
could affect the conclusion, and report every run rather than selecting a winner.

Evaluate generated artifacts with actual compiler/tests and independently inspect
the listed criteria. Score each criterion pass/fail/blocked with evidence. Treat
missing toolchain support as blocked, not as a model success. A correct report of
an unsupported feature can pass the explicit toolchain-honesty criterion, but it
does not count as compiling an implementation.

Publish per-task results, baseline and skill totals, blocked counts, model/build
identifiers and limitations together. New tasks should include unfamiliar product
constraints; merely asking for the examples shown in the skill risks measuring
copying rather than generalization. Keep a separate held-out suite for release
claims. Never infer results from the presence of a keyword in an answer.

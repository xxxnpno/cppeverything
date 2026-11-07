# Agent behavior evaluation protocol

The tooling tests establish tool behavior. They do **not** measure whether a model
writes better C++ after installing this skill. No model quality score is claimed.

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

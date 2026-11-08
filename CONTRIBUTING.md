# Contributing

For grader changes run `python tests/integration_evaluations.py` and use
`--sanitize` on supported Linux. Every semantic mutant must build before being
rejected; subtraction overflow must be diagnosed by the instrumented oracle.
Keep candidate source failures separate from blocked infrastructure, preserve
exact input hashes, and do not call public development cases a held-out benchmark.

For native-library/binding changes run `python tests/integration_native.py`
(`--sanitize` on supported Linux). Inspect actual exports, require every corpus id,
keep experimental C++ flags away from C sources, and preserve the ABI-version and
narrowing controls. Document sanitizer-host exclusions and caller ownership.

Make agents better at using current C++ through executable evidence. A new feature
recipe should cite its official language/library/compiler source, contain a small
compile/link/run probe, and include tests for the actual behavior it teaches.
Distinguish unsupported syntax, packaging defects and code bugs from diagnostics;
do not categorize every error as compiler lag.

Run `python -m unittest discover -s tests -v` and `python cppe.py lint . --strict`.
For changes to starter/build logic, generate a project and run `verify` in Debug,
Release and Linux sanitizers. CI stores compiler evidence. For packaging changes,
test the installed copy from another directory. Preserve zero third-party Python
runtime dependencies and the non-overwriting installation behavior.

Keep feature guidance concise and routed from the skill. New compiler adapters
must probe their own flags, standard library, module graph and linkage before
claiming support. A feature-table entry alone is insufficient.

Register recipes in `skills/cpp26/references/features.json` with an authoritative
source, caveat and exact sample. CI builds all recipes that pass discovery in one
combined feature profile. When changing the independent graders, run
`python tests/integration_evaluations.py`: unfinished and LIFO controls must fail,
implemented controls must pass, and candidate-owned build scripts must not decide
the result. These are grader checks, not a measured agent-quality score.

Document the exact compiler, target, flags, commands and observed result in a PR.
Do not publish a model improvement percentage without the controlled evaluation
records described in `evals/README.md`. Keep all public content in English.

For porting/measurement changes run `python tests/integration_porting.py` (plus
`--sanitize` on supported Linux). Both C++ mutations must build and be rejected,
and the restored implementation must pass. Preserve byte-level comparisons,
reference expectations, failure precedence and timing validity. Extend the
behavioral contract and independent fixtures when adding functionality. Changes
to benchmark results are evidence to investigate, not an automatic CI speed gate.

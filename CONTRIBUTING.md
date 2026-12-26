# Contributing

[Build the native CLI](README.md#native-tools) in `build/native` before running
the full suite. Set `CPPE_CLI` to the executable if using another build tree.
Use the project-local binary for self-verification and keep Python out of the
shipping command implementations.

```sh
ctest --test-dir build/native --output-on-failure
./build/native/bin/cppe verify . --build-dir build/self --build-type Release --timeout 900
python tests/integration_self_hosting.py --cli build/native/bin/cppe
python tests/integration_assembly.py --build-copy --deps build/native/_deps --sweep
```

For the supported GCC x86-64 profile add `--expect-add-jo` to the assembly
suite. On Linux, add `--sanitize` for the generated project and configure
a separate Debug build with `-DCPPE_SANITIZE=ON` for the CLI itself.
Use `--llvm-mca /path/to/llvm-mca` to exercise the optional scheduling
model. Timing is local evidence. CI checks behavior and emitted instructions
on the pinned profile without gating on execution speed.

For a local tokenizer comparison, use a checkout with the v0.6.0 source
revision in its history and fresh report paths.

```sh
python tests/benchmark_lexer.py --output reports/lexer.json --html reports/lexer.html
python tests/benchmark_lexer.py --reserve-sweep --runs 16 --output reports/capacity.json --html reports/capacity.html
```

The script adapts the generated lab with the old and current tokenizer bodies.
A byte regex independently checks each token's offset and length in 512 cases.
The timed calls include result allocation and assignment. The optional sweep
compares five initial vector capacities with the current lexer in six rounds.
Use `tests/benchmark_lint.py` to measure the full command, including startup
and I/O. See the [tokenizer study](docs/tokenizer-study.md) for reproduction
steps and both sets of measurements.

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

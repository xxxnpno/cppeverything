# cppeverything

**Help AI agents build and port software to current C++ — with modules, real builds and evidence.**

[![CI](https://github.com/xxxnpno/cppeverything/actions/workflows/ci.yml/badge.svg)](https://github.com/xxxnpno/cppeverything/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![C++26](https://img.shields.io/badge/C%2B%2B-26-00599C.svg)](skills/cpp26/SKILL.md)

Agents often reach for headers, macros and familiar older patterns, even when a
newer compiler can express the design better. cppeverything gives them a portable
skill, Codex and Claude Code plugin packages, a runnable C++26 module starter and tools that check
what the selected compiler actually supports.

For existing software, it also provides a behavioral porting workflow: compare
the original and replacement on exact CLI results, then collect repeated paired
measurements. The [Python-to-C++ ledger case study](docs/porting.md) is executable,
with an explicit contract, 76 cases and controls that reject broken C++ ports.

The priority is **the newest useful implemented features**. Start with current GCC,
compare released and trunk builds when relevant, and use verified reflection,
contracts, bounded containers or other modern facilities where they fit. Missing
support gets a diagnostic and an upgrade path, not a silent rollback to old C++.

[Recorded GCC 16.2 and source-built GCC 17 evidence](docs/toolchain-evidence.md)
includes exact revisions, recipe coverage and scope; it is a dated snapshot.

## Why this exists — and where Rust fits

The project starts from a frustration: too much software feels slower and heavier
than it should. AI-assisted development makes rewriting performance-critical
software more accessible, and Rust has become an attractive option for that work.
Rust is a strong systems language, and the founder sees room for modern C++ to be
an equally practical choice in an AI-assisted workflow.

The founding concern is a knowledge gap: an AI assistant may reach for the C++
patterns it knows best — headers, macros and older idioms — while making little
use of the newest compiler's modules and language facilities. A rewrite can then
end up in Rust partly because the assistant handles that workflow more reliably,
even when the developer would prefer current C++. This is the project's
motivation and a hypothesis to evaluate, rather than a measured claim about every
model's training data or every Rust rewrite.

cppeverything aims to close that gap: give AI agents the context, working examples
and compiler feedback needed to write current C++ well. The intended direction
is the newest capable compiler, C++26, named modules and application code without
preprocessor directives. Language and implementation choices should follow the
software's requirements, verified toolchain support and measured performance.

## Port existing software

```sh
python cppe.py port example ../ledger --agent codex
python cppe.py verify ../ledger
python cppe.py verify ../ledger --build-type Release
python cppe.py port check ../ledger/port.json --output reports/ledger-check.json
python cppe.py port bench ../ledger/port.json --runs 11 --warmup 2 --output reports/ledger-timing.json
```

The generated project includes the Python original, a C++26 module port, a
behavioral contract and independently calculated fixtures. It covers strict
parsing, prefix overflow, stable ordering, owned results and binary stdio on
Windows/Linux. Timings include startup and I/O; they describe this workload.
Use your own manifest and corpus for a real program. See
[porting guide](skills/cpp26/references/porting.md),
[native boundaries](skills/cpp26/references/boundaries.md) and
[concurrency](skills/cpp26/references/concurrency.md).

For an in-process component, add `--library` to `port example`. The generated
project includes a C++26 shared library, versioned C ABI, typed Python binding
and real C11 consumer. The same corpus runs through the binding in each profile.
See the [native-library walkthrough](docs/native-library.md).

## Create a new project

Requires Python 3.11+. No `pip install` is needed for the CLI.

```sh
git clone https://github.com/xxxnpno/cppeverything.git
cd cppeverything
python cppe.py doctor --cxx g++ --require reflection --require contracts
python cppe.py features reflection --source
python cppe.py init ../fastapp --name fastapp --require reflection --require contracts --agent codex
python cppe.py verify ../fastapp --json --output reports/fastapp.json
python cppe.py verify ../fastapp --build-type Release
```

The starter requires GCC 16.1+ with matching libstdc++ modules, **CMake 4.4.x** and
Ninja 1.11+. GCC 16.2 is the newest release in the research snapshot of 7 November
2026; GCC 17 is in development. The minimum is not a ceiling: prefer the newer
toolchain that passes your required capabilities. [Sources and selection policy](skills/cpp26/references/toolchains.md).

For an isolated Linux toolchain:

```sh
docker build -f containers/Dockerfile -t cppe-gcc .
docker run --rm -it -v "${PWD}:/workspace" cppe-gcc
```

Inside the container, use the same Python commands. On Windows use PowerShell for
the Docker volume example. Native Windows GCC/MinGW is also usable; see
[toolchain notes](docs/tooling.md).

## Install the agent guidance

| Agent | Installation | Entry point |
| --- | --- | --- |
| Codex plugin | Commands below, or the repository marketplace in the Plugins Directory | Bundled `cpp26` skill |
| Codex skill only | `python cppe.py install --project /path/to/project --agent codex` | Project-local `.agents/skills/cpp26/SKILL.md` |
| Claude Code skill | `python cppe.py install --project /path/to/project --agent claude` | Project-local `.claude/skills/cpp26/SKILL.md` |
| Claude Code plugin | Commands below | `/cppeverything:cpp26` |
| Other skill-aware agents | Copy `skills/cpp26/` to the agent's documented skill location | `SKILL.md` |
| Any coding agent | Ask it to read `skills/cpp26/SKILL.md` in a checkout | Explicit prompt |

In a Codex CLI with plugin commands:

```sh
codex plugin marketplace add xxxnpno/cppeverything
codex plugin add cppeverything@cppeverything
```

The portable root `plugin.json` packages the same `skills/cpp26/` directory.
The repository catalog is `.agents/plugins/marketplace.json`. Supported desktop
clients can also install from that source through their Plugins Directory.
See [the official packaging documentation](https://developers.openai.com/plugins/build/plugins).
The repository provides the package and catalog; it is not a listing in the
universal public Plugins Directory.

In Claude Code:

```text
/plugin marketplace add xxxnpno/cppeverything
/plugin install cppeverything@cppeverything
```

For local plugin development: `claude --plugin-dir /path/to/cppeverything`.
Skill-only installation and `init --agent` are project-local and never overwrite
an existing skill directory. Plugin installation uses the host's own plugin
scope/cache. The skill includes its tools, references, starter, evaluation tasks
and license, so it works without a sibling checkout. No startup hooks or hosted
service are required.

Claude also exposes `/cppeverything:cpp26-init`, `/cppeverything:cpp26-review`
and `/cppeverything:cpp26-verify`. They route to the same shared guidance rather
than duplicating the policy. Codex can invoke `$cpp26` with the requested task.

Example prompt after installation:

> Use the cpp26 skill. Build this project with named modules and import std, with
> no application preprocessor directives. Compare my installed GCC release and
> trunk compilers, use the newest verified features that help the design, and
> report the exact compiler, capability evidence and test results.

## What is executable

| Command | Observable result |
| --- | --- |
| `features` | Search 22 source-backed recipes, with exact syntax, flags, caveats and primary references |
| `port example` | Generate an inspectable Python-to-C++ ledger port and 76-case contract; `--library` adds C/Python consumers |
| `port check` | Compare exact stdout/stderr bytes and exit status against the original and golden cases |
| `port bench` | Require correctness, then collect raw paired process timings and artifact fingerprints |
| `doctor` | Compile/link/run evidence for the catalog plus import std and named modules |
| `compare` | Rank supplied GCC installations by required-profile success, verified feature count and version |
| `init` | Create a named C++26 module project in an empty directory |
| `install` | Copy a self-contained skill into one selected project |
| `lint` | Check selected lexical policies, with source locations and optional JSON |
| `verify` | Combined required-feature profile, strict lint, CMake/Ninja build, CTest/JUnit and a structured stage report |
| `eval prepare` / `eval grade` | Unfinished agent task workspaces and independent artifact grading |

```sh
python cppe.py compare --cxx /opt/gcc-release/bin/g++ --cxx /opt/gcc-trunk/bin/g++ --require reflection --json --output reports/comparison.json
python cppe.py lint ../fastapp --strict --json
python cppe.py verify ../fastapp --sanitize
```

Sanitizers use a separate Linux build profile. Compiler flags and standard-library
module caches stay isolated. The verifier saves `verification.json`, including
failed and skipped stages, selected compiler-artifact fingerprints, capability
evidence and CTest's `ctest.xml`. It probes only baseline/required features in
their combined flags; full `doctor` explores the catalog. See
[command/configuration details](docs/tooling.md).

## Evaluate an agent's output independently

```sh
python cppe.py eval prepare checked_total ../candidate --agent codex
# Ask the agent to implement ../candidate/TASK.md.
python cppe.py eval grade checked_total ../candidate --json --output reports/candidate.json
```

The grader supplies its own CMake and tests and copies only the specified candidate
sources. `checked_total` adds an integer oracle; `bounded_queue` checks FIFO behavior
against an independent sequence model. `ranked_selection` combines function_ref,
optional references and non-copyable records with an 80-case max-index oracle.
Its contract checks stable ties, exact callback order/count, alias identity,
exceptions and int64 precision. Editing candidate CMake/tests/config cannot make
the owned grader pass. Known-good and compiled mutation controls run in CI.
Use `eval grade --sanitize` for the supported Linux ASan/UBSan profile. See
the [grader reference](skills/cpp26/references/evaluation.md).

These checks measure an artifact's behavior and selected policy. They do not
establish that a model loaded the skill, that every semantic property is safe, or
that the skill improves model quality. Paired model evaluation still requires
actual agent runs with recorded identities, traces and both arms. The portable
[eval prompts](skills/cpp26/evals/evals.json) and
[protocol](evals/README.md) support that work without fabricated scores.

## The C++ profile

```cpp
export module app.total;
import std;

export namespace app {
    enum class error { overflow };
    [[nodiscard]] auto total(std::span<const std::int64_t> values)
        -> std::expected<std::int64_t, error>;
}
```

The [complete starter](skills/cpp26/assets/starter) separates interface,
implementation and consumers. It validates integer input, checks overflow before
addition and tests behavior in both Debug and Release. Project code has no
preprocessor directives; compiler and standard-library internals may use them.

The skill also defines syntax conventions: named functions use explicit trailing
return types, the entry point is `auto main(...) -> int`, and main omits a redundant
final `return 0;`. The implicit zero-success rule belongs to main; ordinary
non-void value-returning functions must still return their result. Fixed-width
integers are selected from the data contract, rather than substituted blindly.
Template parameters use role names such as `Element`, `Range`, `Enum` and
`ValueTypes`. [Generic-code guidance](skills/cpp26/references/generic-code.md)
also covers concepts, forwarding, view lifetimes, numeric conversions and
unnecessary abstraction.

The [feature recipes](skills/cpp26/assets/probes) contain runnable reflection-based
enum names, contracts with independent input validation, inplace_vector capacity
handling and pack indexing, optional references/ranges, constexpr exceptions,
structured-binding packs, expansion statements and more. `init --require <feature>`
adds the corresponding recipe to CTest and configures its flags. Contracts also
run with checking ignored, so input validation is exercised in both modes.

Modern C++ does not establish performance or memory safety by itself. Measure
representative workloads, make ownership explicit and test failure paths. This
project provides compiler evidence and selected policy checks; it does not claim
complete C++26 support, a universally best compiler, automatic memory safety or a
measured improvement in AI output quality. [Evaluation protocol](evals/README.md).

## Where this fits

The closest projects found were [cpp26-adapter](https://github.com/parasxos/cpp26-adapter),
[ai-for-modern-cpp](https://github.com/thecompez/ai-for-modern-cpp) and
[low-level-dev-skills](https://github.com/mohitmishra786/low-level-dev-skills).
The second research pass also inspected Trail of Bits, Superpowers, Anthropic's
evaluation format and Addy Osmani's skill evaluations. They cover related ground.
This repository concentrates on GCC capability
selection, `import std`, no application preprocessing and executable checks.
[Research and design decisions](docs/related-work.md).

## Development

```sh
python -m unittest discover -s tests -v
python cppe.py lint . --strict
python tests/integration_evaluations.py
python tests/integration_porting.py --sanitize
```

CI runs Python tests, a pinned GCC release, a moving latest image, all recipes that
passed discovery in a combined CMake profile, Debug/Release, Linux ASan/UBSan and
independent evaluator controls, and the ledger port's differential/mutation checks.
The ledger is checked in Debug, Release and Linux ASan/UBSan profiles. Shared-CI
timings are diagnostic and never a speed threshold. A separate
[GCC trunk workflow](.github/workflows/trunk.yml) builds official source and saves
the exact revision with its probe evidence. It runs on source-build recipe changes
and can be dispatched manually with a specific GCC revision. The
[trunk guide](docs/tooling.md#testing-gcc-trunk) explains the cost and reproduction.

Start at [the skill](skills/cpp26/SKILL.md), [tooling](docs/tooling.md),
[contributing](CONTRIBUTING.md) or [the roadmap](docs/roadmap.md). MIT licensed.

# cppeverything

**Help AI coding agents use the newest verified C++ — with modules, real builds and evidence.**

[![CI](https://github.com/xxxnpno/cppeverything/actions/workflows/ci.yml/badge.svg)](https://github.com/xxxnpno/cppeverything/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![C++26](https://img.shields.io/badge/C%2B%2B-26-00599C.svg)](skills/cpp26/SKILL.md)

Agents often reach for headers, macros and familiar older patterns, even when a
newer compiler can express the design better. cppeverything gives them a portable
skill, Codex and Claude Code plugin packages, a runnable C++26 module starter and tools that check
what the selected compiler actually supports.

The priority is **the newest useful implemented features**. Start with current GCC,
compare released and trunk builds when relevant, and use verified reflection,
contracts, bounded containers or other modern facilities where they fit. Missing
support gets a diagnostic and an upgrade path, not a silent rollback to old C++.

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

## Try it

Requires Python 3.11+. No `pip install` is needed for the CLI.

```sh
git clone https://github.com/xxxnpno/cppeverything.git
cd cppeverything
python cppe.py doctor --cxx g++ --require reflection --require contracts
python cppe.py init ../fastapp --name fastapp --require reflection --require contracts
python cppe.py install --project ../fastapp --agent codex
python cppe.py verify ../fastapp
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
Installations are explicit and project-local; existing skill directories are
never overwritten. The skill includes its tools, references, starter and license,
so it works without a sibling checkout. No startup hooks or hosted service are required.

Example prompt after installation:

> Use the cpp26 skill. Build this project with named modules and import std, with
> no application preprocessor directives. Compare my installed GCC release and
> trunk compilers, use the newest verified features that help the design, and
> report the exact compiler, capability evidence and test results.

## What is executable

| Command | Observable result |
| --- | --- |
| `doctor` | Compile/link/run evidence for ten samples: import std, named modules and eight language/library facilities |
| `compare` | Rank supplied GCC installations by required-profile success, verified feature count and version |
| `init` | Create a named C++26 module project in an empty directory |
| `install` | Copy a self-contained skill into one selected project |
| `lint` | Check selected lexical policies, with source locations and optional JSON |
| `verify` | Strict lint, required capability probes, CMake/Ninja build and CTest |

```sh
python cppe.py compare --cxx /opt/gcc-release/bin/g++ --cxx /opt/gcc-trunk/bin/g++ --require reflection --json --output reports/comparison.json
python cppe.py lint ../fastapp --strict --json
python cppe.py verify ../fastapp --sanitize
```

Sanitizers use a separate Linux build profile. Compiler flags and standard-library
module caches stay isolated. See [command/configuration details](docs/tooling.md).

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
handling and pack indexing. `init --require <feature>` adds the corresponding
recipe to the generated project's CTest suite and configures its flags.

Modern C++ does not establish performance or memory safety by itself. Measure
representative workloads, make ownership explicit and test failure paths. This
project provides compiler evidence and selected policy checks; it does not claim
complete C++26 support, a universally best compiler, automatic memory safety or a
measured improvement in AI output quality. [Evaluation protocol](evals/README.md).

## Where this fits

The closest projects found were [cpp26-adapter](https://github.com/parasxos/cpp26-adapter),
[ai-for-modern-cpp](https://github.com/thecompez/ai-for-modern-cpp) and
[low-level-dev-skills](https://github.com/mohitmishra786/low-level-dev-skills).
They cover related ground. This repository concentrates on GCC capability
selection, `import std`, no application preprocessing and executable checks.
[Research and design decisions](docs/related-work.md).

## Development

```sh
python -m unittest discover -s tests -v
python cppe.py lint . --strict
```

CI runs Python tests, a pinned GCC release, a moving latest image, Debug/Release
module builds and Linux ASan/UBSan. An opt-in
[GCC trunk workflow](.github/workflows/trunk.yml) builds official source and saves
the exact revision with its probe evidence. The
[trunk guide](docs/tooling.md#testing-gcc-trunk) explains the cost and reproduction.

Start at [the skill](skills/cpp26/SKILL.md), [tooling](docs/tooling.md),
[contributing](CONTRIBUTING.md) or [the roadmap](docs/roadmap.md). MIT licensed.

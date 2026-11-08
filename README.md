<h1 align="center">cppeverything</h1>

<p align="center"><strong>Give AI coding agents the C++ you actually want them to write.</strong></p>
<p align="center">Current GCC. C++26. Named modules. Compiler evidence.</p>

<p align="center">
  <a href="https://github.com/xxxnpno/cppeverything/actions/workflows/ci.yml"><img src="https://github.com/xxxnpno/cppeverything/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="skills/cpp26/SKILL.md"><img src="https://img.shields.io/badge/C%2B%2B-26-00599C.svg" alt="C++26"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="MIT license"></a>
</p>

<p align="center">
  <a href="#get-started">Get started</a> ·
  <a href="#native-tools">Native tools</a> ·
  <a href="#port-existing-software">Port software</a> ·
  <a href="docs/tooling.md">Documentation</a> ·
  <a href="CONTRIBUTING.md">Contribute</a>
</p>

cppeverything is a skill and toolkit for agents that build, port and review modern
C++. It gives Codex, Claude Code and other skill-aware agents focused guidance,
working module projects, source-backed feature recipes and executable checks
against the selected compiler.

> **Native rewrite in progress.** The new C++26 CLI currently implements feature
> search, project generation, skill installation, lint, compiler probing,
> comparison and verification. Porting and evaluation commands are being migrated. The Python
> implementation remains the migration oracle until the full native port passes.
> See the [self-hosting contract](docs/self-hosting.md).

## Get started

Install the shared `cpp26` skill through your agent's plugin system:

**Codex**

```sh
codex plugin marketplace add xxxnpno/cppeverything
codex plugin add cppeverything@cppeverything
```

**Claude Code**

```text
/plugin marketplace add xxxnpno/cppeverything
/plugin install cppeverything@cppeverything
```

Then ask your agent:

> Use the cpp26 skill. Build this project with named modules and import std.
> Use the newest verified GCC features that improve the design. Keep application
> code free of preprocessor directives, test behavior, and report the compiler
> and build evidence.

For other agents, copy [`skills/cpp26/`](skills/cpp26) to their documented skill
location, or ask them to read its `SKILL.md` from a checkout. Both plugin packages
use that same directory. Installation is explicit; no startup hooks or hosted
service are required.

## Why C++ — and where Rust fits

Too much software feels slower and heavier than it should. AI makes ambitious
rewrites more accessible, and Rust is a strong choice for systems work. But a
developer who wants current C++ can still receive code built around headers,
macros and older idioms, with little use of the compiler's newer facilities.

The founding idea is that this gap can push a rewrite toward Rust because the
agent handles that workflow more reliably. That is a motivation to investigate,
not a measured claim about every model or Rust project. cppeverything makes modern
C++ a practical option by putting useful context, runnable examples and real
compiler feedback into the agent's workflow.

The direction is the newest capable compiler and useful implemented features.
A version number is insufficient: probe exact syntax, build the actual project
and measure its workload. Language choice alone guarantees neither speed nor
memory safety.

## What you get

| Capability | What makes it useful |
| --- | --- |
| **Agent guidance** | One shared skill for Codex, Claude Code and other agents; focused references load as needed |
| **Current C++** | 22 source-backed recipes, including reflection, contracts, function_ref, optional references and inplace_vector |
| **Compiler checks** | Compile, link and run exact recipes; compare supplied GCC releases and trunk builds |
| **Module projects** | C++26, `import std`, CMake/Ninja, isolated profiles and explicit interop boundaries |
| **Behavioral ports** | Exact binary stdout/stderr and exit comparisons before paired process measurements |
| **Independent graders** | Owned tests and Python oracles check artifacts, with compiled mutation controls |

The skill covers details agents often miss: descriptive template parameters,
constraints, forwarding, borrowed lifetimes, callback semantics, numeric
conversions and `auto main() -> int`. Read the
[C++ profile](skills/cpp26/SKILL.md#write-the-project) and
[generic-code guide](skills/cpp26/references/generic-code.md).

## Native tools

The new CLI uses the project's own C++26 guidance: named modules, `import std`,
explicit ownership and tested boundaries. Building requires **GCC 16.1+** with
matching libstdc++ modules, **CMake 4.4.x** and **Ninja 1.11+**. Prefer the newest
verified compiler. The first build downloads checksum-pinned JSON/TOML/XML libraries.

```sh
git clone https://github.com/xxxnpno/cppeverything.git
cd cppeverything
cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --parallel 2

./build/native/bin/cppe features reflection --source
./build/native/bin/cppe doctor --require function_ref --required-only
./build/native/bin/cppe init ../fastapp --name fastapp --require function_ref --agent codex
./build/native/bin/cppe lint ../fastapp --strict
./build/native/bin/cppe verify ../fastapp
./build/native/bin/cppe verify ../fastapp --build-type Release
```

On Windows use `build/native/bin/cppe.exe`. Select another GCC with
`-DCMAKE_CXX_COMPILER=/path/to/g++` in a fresh build directory. A copied skill can
also build directly from its `native/` directory. The native commands do not
launch Python; independent tests and Python examples use Python explicitly.

The verifier saves compiler/artifact fingerprints, capability evidence, build
stages and CTest/JUnit results. Sanitizer verification uses Linux GCC:

```sh
./build/native/bin/cppe verify ../fastapp --sanitize
```

See [tooling](docs/tooling.md),
[toolchain selection](skills/cpp26/references/toolchains.md) and
[the native migration](docs/self-hosting.md).

## Port existing software

Generate the complete Python-to-C++ ledger case study, or use your own manifest:

```sh
python cppe.py port example ../ledger --agent codex
python cppe.py verify ../ledger --build-type Release
python cppe.py port check ../ledger/port.json --output reports/check.json
python cppe.py port bench ../ledger/port.json --runs 11 --warmup 2 --output reports/timing.json
```

The case study has an explicit contract and **76 cases** covering parsing,
overflow, ordering, capacity, error precedence and binary I/O. Add `--library`
to generate a shared library with a versioned C ABI, typed Python binding and real
C/C++ consumers. [Porting walkthrough](docs/porting.md) ·
[Native-library walkthrough](docs/native-library.md).

Benchmarking starts only after correctness checks pass. Reports keep raw paired
observations and artifact hashes; process timings include startup and I/O.
Shared CI timings are diagnostic, with no speed threshold.

## Check an agent's result

```sh
python cppe.py eval prepare ranked_selection ../candidate --agent codex
# Ask the agent to implement ../candidate/TASK.md.
python cppe.py eval grade ranked_selection ../candidate --json --output reports/candidate.json
```

Public development tasks cover checked integers, a bounded FIFO and borrowed
ranked selection. The grader supplies its own build/tests and copies only allowed
candidate sources. Controls confirm that good implementations pass and compiled
semantic mutations fail. [Task contracts and grading](skills/cpp26/references/evaluation.md).

These are artifact checks. They do not establish that a skill was loaded or that
it improves a model's output. The [evaluation protocol](evals/README.md) separates
those claims and preserves blocked runs.

## Evidence and development

[Recorded GCC release/trunk results](docs/toolchain-evidence.md) include exact
revisions, recipe coverage and limitations. CI exercises real module builds,
Debug/Release, Linux ASan/UBSan, graders, behavioral ports and native consumers.
Successful recipes establish tested behavior, not complete C++26 conformance.

```sh
ctest --test-dir build/native --output-on-failure
```

Read [contributing](CONTRIBUTING.md) for the full test matrix,
[related work](docs/related-work.md) for research and design decisions, and
[the roadmap](docs/roadmap.md) for remaining work. MIT licensed.

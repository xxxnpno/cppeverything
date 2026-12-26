<h1 align="center">cppeverything</h1>

<p align="center"><strong>Give AI coding agents the C++ you actually want them to write.</strong></p>
<p align="center">C++26 named modules, real GCC builds and assembly you can measure.</p>

<p align="center">
  <a href="https://github.com/xxxnpno/cppeverything/actions/workflows/ci.yml"><img src="https://github.com/xxxnpno/cppeverything/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="skills/cpp26/SKILL.md"><img src="https://img.shields.io/badge/C%2B%2B-26-00599C.svg" alt="C++26"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="MIT license"></a>
</p>

<p align="center">
  <a href="#get-started">Get started</a> ·
  <a href="#native-tools">Native tools</a> ·
  <a href="#inspect-and-measure">Assembly</a> ·
  <a href="#port-existing-software">Port software</a> ·
  <a href="docs/tooling.md">Documentation</a> ·
  <a href="CONTRIBUTING.md">Contribute</a>
</p>

cppeverything is a skill and toolkit for agents that build, port and review modern
C++. It gives Codex, Claude Code and other skill-aware agents focused guidance,
working module projects, source-backed feature recipes and executable checks
against the selected compiler.

The CLI is itself a C++26 module project. We used the plugin to verify its
own build, inspect its linter and time the old and new binaries on identical
inputs. The [0.7.0 tokenizer study](docs/tokenizer-study.md) shows what changed in
the linked code, how the complete command performed and how to repeat the
experiment. The [earlier study](docs/assembly-study.md) covers checked
addition and the original linter rewrite.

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
> Find the hot loop, preserve its behavior and compare Release builds. Show
> me the linked instructions and paired timings on representative inputs.
> Explain which version you would ship for my CPU.

For other agents, copy [`skills/cpp26/`](skills/cpp26) to their documented skill
location, or ask them to read its `SKILL.md` from a checkout. Both plugin packages
use that same directory. The package ships source. Follow the
[build instructions](#native-tools) or ask the agent to build the local CLI
from the skill. Installation runs no startup hooks.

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
| **Current C++** | 23 source-backed recipes, including reflection, contracts, function_ref, optional references and inplace_vector |
| **Compiler checks** | Compile, link and run exact recipes; compare supplied GCC releases and trunk builds |
| **Module projects** | C++26, `import std`, CMake/Ninja, isolated profiles and explicit interop boundaries |
| **Behavioral ports** | Exact binary stdout/stderr and exit comparisons before paired process measurements |
| **Assembly** | Find functions in linked binaries or objects, diff instructions, enforce checks and model a loop with llvm-mca |
| **Performance** | Compare implementations and GCC flags with checked inputs, paired timings and standalone HTML reports |
| **Independent graders** | Grader-owned tests and frozen expected data catch compiled semantic mutations |

The skill covers details agents often miss: descriptive template parameters,
constraints, forwarding, borrowed lifetimes, callback semantics, numeric
conversions and `auto main() -> int`. Read the
[C++ profile](skills/cpp26/SKILL.md#write-the-project) and
[generic-code guide](skills/cpp26/references/generic-code.md).

## Native tools

The CLI uses the project's own C++26 guidance: named modules, `import std`,
explicit ownership and tested boundaries. Building requires **GCC 16.1+** with
matching libstdc++ modules, **CMake 4.4.x** and **Ninja 1.11+**. Prefer the newest
verified compiler. The first build downloads checksum-pinned JSON/TOML/XML libraries.

```sh
git clone https://github.com/xxxnpno/cppeverything.git
cd cppeverything
cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --parallel 2
ctest --test-dir build/native --output-on-failure

./build/native/bin/cppe features reflection --source
./build/native/bin/cppe doctor --require function_ref --required-only
./build/native/bin/cppe init ../fastapp --name fastapp --require function_ref --agent codex
./build/native/bin/cppe lint ../fastapp --strict
./build/native/bin/cppe verify ../fastapp
./build/native/bin/cppe verify ../fastapp --build-type Release
```

On Windows use `build/native/bin/cppe.exe`. To select another compiler, add
`-DCMAKE_CXX_COMPILER=/path/to/g++` when configuring a fresh directory.
For a [copied skill](skills/cpp26/SKILL.md#build-the-toolkit), use its
`native/` as the CMake source. The CLI runs without Python. Python 3.11+
is used for the test suite, the optional legacy launcher and the Python examples.

The verifier saves compiler/artifact fingerprints, capability evidence, build
stages and CTest/JUnit results. Sanitizer verification uses Linux GCC:

```sh
./build/native/bin/cppe verify ../fastapp --sanitize
```

See [tooling](docs/tooling.md),
[toolchain selection](skills/cpp26/references/toolchains.md) and
[self-hosting](docs/self-hosting.md).

## Inspect and measure

The example keeps the old manual bounds checks alongside the generated C++26
`::ckd_add` implementation. Both must fail at the first overflowing prefix.
Run these commands with GNU objdump and a GCC x86-64 ELF or PE/COFF build.

```sh
./build/native/bin/cppe asm example ../sum-lab
./build/native/bin/cppe asm bench ../sum-lab --runs 21 --warmup 4 --html reports/sum.html --output reports/sum.json
./build/native/bin/cppe asm sweep ../sum-lab --profile release --profile O2 --profile O3 --profile Os --html reports/flags.html
./build/native/bin/cppe asm sweep ../sum-lab --variant ../sum-lab/variants/group4.cpp --variant ../sum-lab/variants/group8.cpp --rounds 6 --min-gain 3 --html reports/loops.html
```

On one GCC 16.2 x86-64 Linux Release build, the checked function went from
**31 instructions to 16** and **104 bytes to 43**. The report shows the
actual labels, bytes, branch targets, timings and raw samples. Open it offline.
Use fresh report paths for each run.

The [sweep report](skills/cpp26/references/assembly.md#read-a-sweep)
compares each alternative to your original source under the first profile.
By default it measures four rounds in alternating order. A change must save
at least 3% in every round and across all samples. For each call order, the
median saving across rounds and the pooled saving must both reach 3%.
The plugin excludes builds that fail checks or match the original machine code.
Check each workload before choosing. Use `--rounds 1` for a quick look.

For a real application, start with a profile and find the linked hot function.
Use the actual executable name and the exact demangled symbol if needed.

```sh
./build/native/bin/cppe asm list ./app --filter total
./build/native/bin/cppe asm inspect ./app --symbol checked_total --baseline ./previous-app --html reports/diff.html
```

See the [assembly guide](skills/cpp26/references/assembly.md) for instruction
checks, source variants, GCC vectorization diagnostics and optional LLVM
scheduling analysis. Choose code using behavior and timings on the target CPU.
Static counts alone cannot determine the fastest implementation.

## Port existing software

Generate the complete Python-to-C++ ledger case study, or use your own manifest:

```sh
./build/native/bin/cppe port example ../ledger --agent codex
./build/native/bin/cppe verify ../ledger --build-type Release
./build/native/bin/cppe port check ../ledger/port.json --output reports/check.json
./build/native/bin/cppe port bench ../ledger/port.json --runs 11 --warmup 2 --output reports/timing.json
```

The case study runs a Python reference against C++ with an explicit contract and **76 cases** covering parsing,
overflow, ordering, capacity, error precedence and binary I/O. Add `--library`
to generate a shared library with a versioned C ABI, typed Python binding and real
C/C++ consumers. [Porting walkthrough](docs/porting.md) ·
[Native-library walkthrough](docs/native-library.md).

Benchmarking starts only after correctness checks pass. Reports keep raw paired
observations and artifact hashes; process timings include startup and I/O.
Shared CI timings are diagnostic, with no speed threshold.

## Check an agent's result

```sh
./build/native/bin/cppe eval prepare ranked_selection ../candidate --agent codex
# Ask the agent to implement ../candidate/TASK.md.
./build/native/bin/cppe eval grade ranked_selection ../candidate --json --output reports/candidate.json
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
./build/native/bin/cppe verify . --build-dir build/self --build-type Release
python -m unittest discover -s tests -v
```

Read [contributing](CONTRIBUTING.md) for the full test matrix,
[related work](docs/related-work.md) for research and design decisions, and
[the roadmap](docs/roadmap.md) for remaining work. MIT licensed.

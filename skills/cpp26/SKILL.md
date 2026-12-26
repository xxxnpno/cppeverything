---
name: cpp26
description: Build, port, optimize and review C++26 with verified GCC features, named modules and import std. Use for compiler selection, native ports, C++ performance work, assembly inspection, code generation regressions and kernel benchmarks. Preserve the project's target and compatibility requirements.
license: MIT
---

# C++ with executable evidence

The toolkit and starter use GCC 16.1+ with matching libstdc++ modules,
CMake 4.4.x and Ninja 1.11+. Python is optional for the CLI.

Use the newest implemented C++ facilities that improve the requested design.
The compiler's actual capabilities are the authority for what can be shipped.
Prefer a newer toolchain over an older coding pattern when the project permits it.
The supplied profile targets C++26; it does not claim complete ISO conformance.

## Build the toolkit

In this guide `cppe` means the compiled program from this skill. Reuse an
existing build of this version. For a fresh, writable skill directory, run
these commands from the directory containing `SKILL.md`.

```sh
cmake -S native -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --parallel 2
./build/native/bin/cppe --version
```

Use `cppe.exe` on Windows. From a repository checkout, use `-S .` in the
repository root. To keep an installed skill read-only, build into a fresh
project-local directory and pass `--skill-root /path/to/cpp26` before the
command. CMake downloads three checksum-pinned parser libraries on first
configure. Never run untrusted builds, commands or candidate programs.
Use Python 3.11+ for the Python example applications or test suite.

## Route the task

Read [workflows](references/workflows.md) for the relevant create, migrate,
review, diagnose or optimize path. Load only the guides the task needs:

| Task | Reference |
| --- | --- |
| Select a facility or exact syntax | `cppe features "query" --source` and [catalog](references/features.json) |
| Compiler choice / required capabilities | [Toolchains](references/toolchains.md) |
| Modules / CMake / platform boundaries | [Modules](references/modules.md) |
| Functions / integer types / facility choice | [Idioms](references/idioms.md) |
| Templates / borrowing / forwarding / conversions | [Generic code](references/generic-code.md) |
| Build failure | [Diagnostics](references/diagnostics.md) |
| Measured optimization | [Performance](references/performance.md) |
| Inspect assembly, test instruction selection or compare hot loops | [Assembly and benchmarks](references/assembly.md) |
| Port from Python/Rust/JavaScript or replace a program | [Porting and differential checks](references/porting.md) |
| Native extension / C ABI / platform wrapper | [Boundaries and deployment](references/boundaries.md) |
| Threads / callbacks / cancellation / shutdown | [Concurrency](references/concurrency.md) |
| Grade a provided development-task artifact | [Independent artifact checks](references/evaluation.md) |

## Select the toolchain

`features` searches source-backed recipes without assuming local support. `doctor`
compiles/links/runs the catalog; repeated `--require <feature>` options define the
required profile. `compare --cxx <release> --cxx <trunk>` ranks supplied GCCs by
required-profile success, verified sample coverage, then version. This ranks
capability, not speed or complete conformance. Preserve user-chosen compatibility
requirements and check official sources when choosing the newest available build.

A failed probe needs its diagnostic read. It does not automatically identify
missing implementation, a package defect or a code bug. Never invent syntax,
classify all errors as compiler lag, silently lower the standard, or replace
modules with headers to obtain a passing check.

## Write the project

- New application code uses named modules (`export module name;`, `module name;`)
  and `import std;`, without `#include`, `#define`, `#ifdef` or `#pragma`.
  Modules and `import std` originate in earlier standards; they remain the C++26
  profile's foundation. The compiler/library can use preprocessing internally.
- Use explicit trailing return types for named functions: `auto function(...) -> Result`.
  Write the program entry point as `auto main() -> int` (or the `argc`/`argv`
  variant). Its declared return type must be `int`; `std::int32_t` works only on
  implementations where it aliases `int`, so it is not the portable default.
  Omit a redundant final `return 0;` in `main`: reaching its closing brace means
  success. Preserve explicit error/test-result returns. This special rule does
  not permit falling off the end of an ordinary non-void value-returning function.
  Choose fixed-width integers when the data contract requires a width, rather than
  replacing every `int` mechanically. These syntax conventions do not imply a
  performance improvement. See [function and integer conventions](references/idioms.md#functions-main-and-integer-types).
- Name template parameters by their role: `Element`, `Range`, `Callable`,
  `Predicate`, `Enum`, `Representation`, `Capacity`, `Index`; use plural names for
  packs such as `ValueTypes`. Avoid unexplained `T`, `C`, `R`, numbered variants,
  and library-internal reserved identifiers in new project code. Use standard
  concepts for the operations actually required; keep constraints minimal and
  preserve ownership/value-category semantics. Read
  [generic code and review traps](references/generic-code.md) for templates and
  for reviews involving forwarding, views, casts or automatic modernization.
- Prefer values, RAII, explicit ownership, concepts where constraints help,
  `std::span`/`std::string_view` for borrowed inputs and `std::expected` for
  recoverable failures. Prove that borrowed data outlives its uses. Views do not
  acquire ownership, and ranges do not prevent dangling references.
- Use C++26 facilities actively when their exact form passes the toolchain probe
  and fits the task: bounded storage with `inplace_vector`, pack indexing,
  reflection, contracts or newer implemented facilities. A successful small probe
  is a starting point; test the actual use, including its module interactions.
- Contracts express internal preconditions/invariants. Validate untrusted input
  with runtime logic that still runs when contract checks are disabled.
- Keep C/platform/legacy interoperation in an explicit wrapper boundary. If one
  needs preprocessing, expose a module API and record the narrow path exception
  in `cppe.toml`. Do not spread macros through application code.
- Use CMake `FILE_SET CXX_MODULES`, Ninja and separate build directories for
  compiler/flag profiles. Do not commit or distribute compiler-specific BMIs.

Read [modules and builds](references/modules.md) for module/CMake changes,
[modern C++ decisions](references/idioms.md) for API and language choices, and
[performance](references/performance.md) when optimizing. Read only what the task
needs. The starter under `assets/starter/` is executable reference code.
For exact modern syntax, use the runnable examples under `assets/probes/`:
`reflection.cpp` implements enum-to-name with reflection/expansion statements;
`contracts.cpp` preserves external validation; `inplace_vector.cpp` tests capacity
failure. Other files match the feature names listed by `cppe features`.

## Optimize a hot path

Start with the user's workload and deployment CPU. Preserve an independent
correctness check and a Release baseline. Inspect the emitted function or
its inlined caller with `asm list` and `asm inspect`. Try competing algorithms
or source forms, then compare the actual binaries and repeated measurements.
Use [the assembly guide](references/assembly.md) for instruction checks,
optional llvm-mca analysis, and the adaptable `asm example`, `bench` and
`sweep` harness. Separate static counts, scheduling estimates and measured
time. For a sweep put the current profile first and set a meaningful minimum
gain before measuring. Check the per-workload decisions, pooled samples,
worst round, order effects and linked bytes. Keep the simpler version when
the evidence cannot distinguish them.

## Port an existing program

Read [porting](references/porting.md) before translating behavior. Define the
input/output, numeric, failure and ownership contract, then choose a useful port
boundary from actual workload evidence. `port check <manifest>` compares exact
stdio bytes and exit status with golden expectations; `port bench <manifest>`
checks all cases before collecting paired process timings. Preserve the manifest,
fixtures, source revision and raw report. These checks cover finite CLI cases;
use product-specific tests for side effects, services and foreign-runtime calls.
`port example <empty-directory>` generates an executable Python-to-C++ ledger
case study with its contract and 76 behavioral cases. Add `--library` for a C ABI,
typed Python binding, C11 consumer and in-process corpus checks; read
[boundaries](references/boundaries.md) for that workflow.

## Generate or verify

```sh
cppe init ./myapp --name myapp --require reflection --agent codex
cppe verify ./myapp --cxx /path/to/g++ --json --output build/verification.json
cppe verify ./myapp --cxx /path/to/g++ --build-type Release
```

`init` requires an empty destination. Its optional `--agent` installs this skill
inside that project without changing global configuration.
The starter automatically requires `checked_add` to catch intermediate
overflow. Each required recipe becomes a separate CTest executable.
`verify` enforces the combined required-feature flags, strict lexical policy,
CMake build and CTest. It saves `verification.json` (including failed/skipped
stages), `capabilities.json`, profile fingerprints and CTest JUnit evidence. It
probes only the required profile; use full `doctor` for capability exploration.
Run ASan/UBSan on a supported Linux GCC configuration with `--sanitize`. Do not
claim sanitizer coverage from a normal build or performance from a Debug run.

The linter only catches selected lexical patterns. It cannot establish lifetime
safety, race freedom, correct synchronization, module visibility or performance.
Review those properties and test behavior. Report the exact compiler, required
feature results, build/test commands and any unverified layer. Never fabricate
test results, speedups, model improvement rates or "best compiler" claims.

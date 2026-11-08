---
name: cpp26
description: Design, generate, port, modernize and review C++26 code using verified current GCC capabilities, named modules and import std. Use for native ports, behavior/performance comparisons, GCC module projects and feature/toolchain selection. Preserve explicitly chosen compiler and compatibility requirements.
license: MIT
---

# C++ with executable evidence

Tools require Python 3.11+. The starter requires GCC 16.1+ with matching libstdc++
modules, CMake 4.4.x and Ninja 1.11+.

Use the newest implemented C++ facilities that improve the requested design.
The compiler's actual capabilities are the authority for what can be shipped.
Prefer a newer toolchain over an older coding pattern when the project permits it.
The supplied profile targets C++26; it does not claim complete ISO conformance.

## Route the task

Read [workflows](references/workflows.md) for the relevant create, migrate,
review, diagnose or optimize path. Load only the guides the task needs:

| Task | Reference |
| --- | --- |
| Select a facility or exact syntax | `scripts/cppe.py features "query" --source` and [catalog](references/features.json) |
| Compiler choice / required capabilities | [Toolchains](references/toolchains.md) |
| Modules / CMake / platform boundaries | [Modules](references/modules.md) |
| Functions / integer types / facility choice | [Idioms](references/idioms.md) |
| Templates / borrowing / forwarding / conversions | [Generic code](references/generic-code.md) |
| Build failure | [Diagnostics](references/diagnostics.md) |
| Measured optimization | [Performance](references/performance.md) |
| Port from Python/Rust/JavaScript or replace a program | [Porting and differential checks](references/porting.md) |
| Native extension / C ABI / platform wrapper | [Boundaries and deployment](references/boundaries.md) |
| Threads / callbacks / cancellation / shutdown | [Concurrency](references/concurrency.md) |
| Grade a provided development-task artifact | [Independent artifact checks](references/evaluation.md) |

## Select the toolchain

Use this skill's actual directory for its bundled `scripts/cppe.py` entry point.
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
failure. Other files match the feature names listed by `doctor --help`.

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
python <skill-directory>/scripts/cppe.py init ./myapp --name myapp --require reflection --agent codex
python <skill-directory>/scripts/cppe.py verify ./myapp --cxx /path/to/g++ --json --output build/verification.json
python <skill-directory>/scripts/cppe.py verify ./myapp --cxx /path/to/g++ --build-type Release
```

`init` requires an empty destination. Its optional `--agent` installs this skill
inside that project without changing global configuration.
Required feature recipes become additional CTest executables in the new project.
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

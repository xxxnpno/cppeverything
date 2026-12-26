# Workflows that change agent decisions

The user's task and existing project constraints define the scope. Use the paths
below to load the relevant guidance, rather than treating every task as a new
project or full migration. A local style convention is not a language rule.

## Create a project

Select the supplied compiler paths from actual requirements. Use `features` to
find exact recipes, and `doctor`/`compare` to test them. Prefer current implemented
facilities; if a required one fails, inspect the diagnostic and choose a newer
toolchain rather than downgrading the design silently.

Use `init <empty-directory> --name <name> --require <feature> --agent codex` (or
`claude`) to create a project with the skill installed locally. Implement the
product in its owning modules; the checked-sum sample is replaceable reference
code, not the product architecture. Required recipes become CTest targets.
Run `verify --json --output <report>` for an inspectable result, then test Release
and relevant sanitizer profiles. Contracts selected as a feature are exercised
with normal checking and ignored checking to preserve input-validation behavior.

## Modify or migrate existing code

For a port across languages or a replacement program, start with
[porting.md](porting.md). Establish the observable contract and a baseline before
translating. Use `port check` for CLI equivalence and `port bench` for paired
process measurements after correctness. Follow [boundaries.md](boundaries.md)
for native extensions/ABIs and [concurrency.md](concurrency.md) for worker lifetime.

Inspect the current build, module ownership and callers before changing an API.
Treat textual C/OS dependencies as explicit integration boundaries. Build-selected
implementation units keep platform macros out of domain modules. Do not spread
conditional includes through project code or mistake header-unit imports for
named modules. Read `modules.md` for the build and compiler constraints.

Move one coherent dependency boundary at a time and retain behavior tests. Avoid
simultaneous naming, ownership, threading and build rewrites unless the task needs
them. Preserve caller lifetimes and error semantics when replacing pointers,
iterators or macros. New syntax does not justify changing an API's ownership.

## Review code

Read the changed API, owning implementation and important callers. Run lexical
policy checks as a first pass, then inspect properties the scanner cannot prove:
view/iterator lifetimes, allocation ownership, invalidation, arithmetic range,
thread shutdown/cancellation and the consistency of module build flags.

Separate three kinds of finding: a demonstrated bug, a project-profile violation,
and an optional design improvement. Cite a concrete path/line and triggering
scenario for a bug. Do not label a conventional short type parameter, a necessary
cast or a valid raw borrow as a language error. Use `generic-code.md` and
`idioms.md` for the project's conventions and their exceptions.

Do not promote every old facility mechanically: contracts cannot replace
unconditional validation, a view does not create ownership, and a sender pipeline
needs actual library/runtime support. Compile and test the actual proposed form.

## Diagnose a build

Start with the first failed stage in `verification.json`, not the final cascading
error. Read that stage's command and first diagnostic; reports preserve the start
and end of both output streams. Read `diagnostics.md` for common module failures.
Fix the cause, then rerun the affected profile. Keep compiler/flag artifacts in
separate build directories; changed driver/frontend/library fingerprints fail
profile reuse rather than quietly consuming old CMIs.

`verify` hashes scanned C++ sources and the top-level build and project
configuration. Within scan roots it also hashes `.c`, `.def`, `.map`, `.cmake`
and `CMakeLists.txt` files. It tracks `cmake/native.cmake` even outside those
roots. These additional inputs bypass C++ policy checks. The scan excludes
the selected build directory, including a custom `--build-dir`. Use a
dedicated output directory. Verification rejects a directory that equals
or contains any configured scan root. A nested output such as `src/out`
is valid for ordinary verification. Keep benchmark builds outside both
`src` and `tests` because the benchmark checks every file there.

A changed input, missing record or interrupted build triggers a clean rebuild
in a reusable Ninja tree. Check the report's `clean_first` and `inputs_sha256`
fields. The digest does not cover every transitive dependency. Choose a fresh
build directory when system headers, external libraries or other untracked
dependencies change.

Use new filenames for explicit `--output` and `--html` reports. The build directory
keeps the most recent verification and CTest results. The verification record
tracks its companion reports by content. If one has been edited, linked or
left without a matching record, choose a fresh `--build-dir`. This also applies
to older builds with an untracked `ctest.xml`, including upgrades from 0.6.0.
Preserve the previous tree if you need its measurements.

`verify` probes only baseline and required features in their combined flag
profile. Use a full `doctor` to explore other capabilities. This avoids repeatedly
probing unrelated facilities during a normal build without inventing cached
support results. No probe result is a claim about complete proposal conformance.

## Optimize

Use `performance.md` to define the workload, collect a Release baseline and
inspect the actual bottleneck. Preserve failure semantics. Record raw repeated
measurements and environment details. Algorithm/data-layout changes precede
unmeasured casts, forced moves, global native-CPU flags or fast-math switches.
For an end-to-end CLI comparison, `port bench` saves raw AB/BA samples and checks
every measured result. It includes startup and capture overhead; use an
in-process benchmark when that is the product's relevant boundary.

For machine code or a tight loop, use [assembly.md](assembly.md). Compare
the production function and caller, then isolate the kernel if useful.
Use a local build and a checked harness. Inspect compiler diagnostics and
rerun the product workload before recommending the change.

## Report completion

State the compiler/target and required features, what changed, which commands
actually completed, and remaining unverified layers. Link `verification.json`
and CTest's `ctest.xml` where useful. Skipped stages and unavailable facilities are
visible evidence, not passing checks. To evaluate an agent-produced artifact, use
the [independent task grader](evaluation.md).

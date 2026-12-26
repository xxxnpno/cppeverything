# Changelog

## 0.7.1 — 2026-12-26

- Rebuild mixed C and C++ projects when a C source, export definition,
  linker map or CMake input changes inside a scan root, even if its timestamp
  stays the same. Keep generated files under the selected build directory
  out of verification. The C++ policy still applies only to C++ inputs.
- Reject build directories that would hide a configured scan root or
  write generated files into a benchmark's input folders.
- Test the generated native library against a same-size, same-timestamp
  change in the C consumer. Require the named test to fail and the restored
  version to pass.

## 0.7.0 — 2026-12-26

- Compare source and compiler variants over balanced rounds. Recommend a
  change only when it clears the requested margin in each round, across all
  samples and in both call orders. Retain all timings and explain each choice.
- Check the linked definition using GNU ld and GNU ar. Block stale builds,
  inactive contract tests, unintended compiler flags and unused candidate
  objects before publishing benchmark results.
- Include GCC cold fragments and reachable local labels in assembly checks.
  Use matching Windows x64 unwind ranges to distinguish linked code from
  alignment and import stubs.
  Show the static size of each back-edge span, per-instruction LLVM estimates
  and resource pressure. Reject ambiguous paths and implicit repetitions.
  Isolate small edits in large functions. Mark an incomplete comparison
  explicitly when the remaining alignment would exceed the memory limit.
- Use the native sweep to tune token storage and byte classification in the
  C++ linter. Use constant space for template depth. Add reproducible
  kernel and whole-tool benchmarks with the host CPU model. Improve
  handling of continued lines, raw strings, templates and module imports.
- Check the physical file behind a C++26 input stream before scanning it.
  Avoid repeated path resolution, skip recursive directory links and reject
  Windows junctions that would redirect an installation outside the project.
- Protect explicit output files and record ownership of build reports.
  Retry brief Windows sharing conflicts after checking for concurrent edits.
  Save a single final verification in fresh temporary sweeps and grader builds.
  **Upgrade** with a fresh `--build-dir` if an older tree has an untracked
  `ctest.xml`. Verification leaves those results intact.

## 0.6.0 — 2026-12-25

- Implement every CLI command in C++26 named modules. Keep a forwarding
  Python launcher for existing scripts and the former implementation in tests.
  Build the native CLI before using either entry point.
- Inspect linked x86-64 ELF and PE/COFF functions, compare instruction bytes
  and branches, enforce instruction checks and optionally model a loop with LLVM.
- Generate checked workloads, compare source and flag variants, and retain raw
  paired timings, code hashes, GCC remarks and offline HTML reports.
  Port and assembly reports require fresh output filenames.
- Probe C++26 checked addition, use it for the starter and ledger, and test
  signed extrema, prefix overflow and cancellation.
- Replace regex-based lint passes with a shared lexical scan. Bound process
  execution and recheck selected artifacts before timing.
- Build and verify the plugin with itself, exercise a standalone installed copy,
  and test broken implementations on Windows and Linux.

## 0.5.0 — 2026-11-08

- Add a distinct public ranked-selection artifact task using C++26 function_ref,
  optional const references and non-copyable records with deletion diagnostics.
- Check exact callback evaluation, stable ties, source identity, immutable input
  and exception propagation; add an independent 80-case Python max-index oracle.
- Validate good Debug/Release/instrumented implementations and six compiled
  semantic mutations, plus a sanitizer-diagnosed subtraction-overflow control.
- Add supported sanitizer grading, exact source-byte hashes/copies and UTF-8
  BOM/line-ending tolerance in interface comparison.
- Separate invalid candidate source from unavailable grader infrastructure and
  preserve feature recipe tests in specialized task builds.
- Keep the selection solution outside the installed skill and label public
  development results separately from held-out/model-quality measurements.

## 0.4.0 — 2026-11-08

- Add an optional C++26 native-library port with a versioned five-function C ABI,
  owned opaque handles, caller-owned outputs and explicit failure/lifetime contracts.
- Supply real C11 and typed Python consumers. Protect read/close across GIL-releasing
  calls, retain library ownership, and make Python cleanup idempotent.
- Use synchronous function_ref in a tested noexcept exception adapter; verify
  allocation, standard and non-standard exception status translation.
- Run the independent corpus through the Python binding in each build profile,
  including Linux ASan with the matching runtime preloaded; scope host leak checking.
- Exercise the C ABI through a C++ RAII client under full native leak checking;
  require a compiled no-release mutation to emit a LeakSanitizer diagnostic.
- Add full-width and beyond-binary64-exact integer output fixtures after a compiled
  narrowing control exposed a gap. The shared corpus now has 76 cases.
- Inspect actual ELF/Windows exports; rebuild and reject ABI-version and integer-
  narrowing mutations, restore the library and recheck consumer behavior.
- Restrict C++ feature flags to C++ translation units and verify a mixed-language
  reflection/contracts profile alongside the C consumer.

## 0.3.0 — 2026-11-07

- Extend the searchable/probed catalog to 22 recipes with C++26 function_ref,
  checked span access and in-place stop state, each with exact lifetime caveats.

- Add byte-preserving differential process checks with explicit golden expectations,
  bounded output, timeouts, exit-status semantics and selected-artifact provenance.
- Use the same bounded executor for compiler/build processes; stop descendant
  work on timeout instead of leaving it running, with regression controls.
- Add correctness-gated paired process measurements with checked warm-ups/samples,
  AB/BA order, raw observations and descriptive dispersion. Suppress invalid ratios.
- Supply a complete Python-to-C++ ledger port with 74 expected cases, sized
  workloads, owned module results, explicit error precedence and Windows binary I/O.
- Rebuild and reject real C++ ordering/partial-output mutations, then restore and
  recheck the correct implementation. Exercise Debug/Release/Linux ASan/UBSan in CI.
- Add source-backed porting, native ABI/ownership, concurrency and deployment
  guidance, with inspected project identities and decisions recorded separately.
- Keep the workflow available after skill-only installation; add a shared-policy
  Claude port command without global hooks or extra host requirements.
- Share one compiler integration pipeline between release/latest and source-built
  trunk; validate trunk recipe changes automatically and save its exact revision.

## 0.2.0 — 2026-11-07

- Inspect additional C++/agent-skill projects and record source identities/design decisions.
- Expand to 19 searchable source-backed recipes, shared by lookup, probing and CMake tests.
- Probe required features with combined flags; fingerprint selected compiler/frontend/library artifacts.
- Save complete verification stages, failed/skipped checks and CTest JUnit evidence.
- Preserve the beginning/end of diagnostics and output produced before a timeout.
- Add independent checked-integer and bounded-FIFO task graders, with oracle/model
  checks and positive/negative/mutation controls. No model score is fabricated.
- Exercise contract input validation with checking ignored as well as enabled.
- Add focused create/migrate/review/diagnose/optimize workflows, Codex UI metadata,
  three Claude commands and project-local skill installation during init.
- Enforce additional lexical modernization conventions and distinguish deleted
  functions from manual delete-expressions.
- Run every discovered recipe in a combined Debug/Release/sanitizer profile in CI.

## 0.1.1 — 2026-11-07

- Add a portable Codex plugin manifest and repository marketplace for the shared skill.
- Define trailing-return, main's implicit-success and integer-type conventions in
  the skill, and apply them to the C++ assets and generated probes.
- Use descriptive template parameters and add sourced generic-code review guidance.
- Guard the CLI's argument-reservation calculation for the permitted argc=0 case.

## 0.1.0 — 2026-11-07

- Portable cpp26 agent skill and Claude Code plugin/marketplace manifests.
- Dependency-free Python CLI for capability probes, compiler comparison, project
  generation, local skill installation, lexical policy and build/test verification.
- Header-free application starter with C++26 named modules, import std, checked
  arithmetic, explicit errors, CMake/Ninja and active Release tests.
- Runnable C++26 feature recipes copied into generated projects as CTest targets
  when selected, including reflection-based enum names and contracts.
- Released/latest GCC CI, Linux ASan/UBSan and opt-in official GCC trunk builds.
- Related-work research, focused engineering references and a model-eval protocol.

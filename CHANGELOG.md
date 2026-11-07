# Changelog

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

# Roadmap

Version 0.6 ships the C++26 CLI, compiler probes, independent graders,
behavioral port checks, linked code inspection and paired benchmarks. C/Python/C++ consumers
exercise ownership, numeric width, exception translation and leak checking.
Recorded release/source-built-trunk results preserve exact compiler evidence.
Public artifact tasks also exercise C++26 borrowing and callback semantics with
independent oracles and compiled grader controls, including sanitizer diagnostics.
Future work should be driven by failing real examples and measured agent behavior.

- Extend the x86-64 inspector only with real artifacts, negative decode
  controls and architecture-specific scheduling tests. Validate other ISAs
  independently before enabling their instruction checks.
- Extend exact feature recipes and product-scale examples as GCC evolves. Keep
  testing module interactions and avoid claiming complete proposal support.
- Run paired agent evaluations and publish raw evidence before claiming an AI
  quality improvement. Preserve model/toolchain/prompt identifiers and failed runs.
- Add Clang/libc++ and MSVC adapters with their own module build and linkage probes
  before offering cross-vendor compiler selection.
- Verify new CMake minor versions and update the explicit import-std gate matrix.
- Broaden ports from the bounded ledger to larger real dependency, Unicode,
  numeric and concurrent components. Preserve independent expected cases and
  publish raw workload-specific evidence before making performance claims.
- Extend product-level observability beyond CLI stdio to relevant memory,
  allocation, CPU and service-latency workloads with appropriate native harnesses.
- Add shrinkable structured generators and stronger independent oracle coverage;
  keep seeded testing distinct from actual coverage-guided native fuzzing.
- Expand independent task coverage beyond checked integers, bounded FIFO and
  borrowed ranked selection, with separate hidden cases for release claims.
  Grader controls remain distinct from
  actual paired model evaluations and trigger/routing tests.
- Keep packaging integrations tied to verified host behavior. A hosted MCP service
  is not required for the current local tools.

Finished behavior and known support belong in tests/reports, not aspirational badges.

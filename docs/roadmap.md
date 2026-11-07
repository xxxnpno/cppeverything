# Roadmap

Version 0.2 establishes a GCC feedback loop, source-backed recipes, independent
artifact graders and native plugin entry points.
Future work should be driven by failing real examples and measured agent behavior.

- Extend exact feature recipes and product-scale examples as GCC evolves. Keep
  testing module interactions and avoid claiming complete proposal support.
- Run paired agent evaluations and publish raw evidence before claiming an AI
  quality improvement. Preserve model/toolchain/prompt identifiers and failed runs.
- Add Clang/libc++ and MSVC adapters with their own module build and linkage probes
  before offering cross-vendor compiler selection.
- Verify new CMake minor versions and update the explicit import-std gate matrix.
- Add representative end-to-end performance examples with reproducible raw data.
  No language-vs-language performance claim is established by this release.
- Expand independent task coverage beyond checked integers and bounded FIFO, with
  separate hidden cases for release claims. Grader controls remain distinct from
  actual paired model evaluations and trigger/routing tests.
- Keep packaging integrations tied to verified host behavior. A hosted MCP service
  is not required for the current local tools.

Finished behavior and known support belong in tests/reports, not aspirational badges.

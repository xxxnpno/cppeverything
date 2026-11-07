# Roadmap

The first release establishes a working GCC feedback loop and portable guidance.
Future work should be driven by failing real examples and measured agent behavior.

- Expand executable feature recipes as GCC implements more reflection, expansion
  statements, senders/receivers and library facilities. Verify module interactions.
- Run paired agent evaluations and publish raw evidence before claiming an AI
  quality improvement. Preserve model/toolchain/prompt identifiers and failed runs.
- Add Clang/libc++ and MSVC adapters with their own module build and linkage probes
  before offering cross-vendor compiler selection.
- Verify new CMake minor versions and update the explicit import-std gate matrix.
- Add representative end-to-end performance examples with reproducible raw data.
  No language-vs-language performance claim is established by this release.
- Add packaging integration only where it removes a demonstrated installation
  problem. A hosted MCP service is not required for the current local tools.

Finished behavior and known support belong in tests/reports, not aspirational badges.

# Project contract

Use C++26, named modules and `import std;`. Keep application sources free of
preprocessor directives. Run the installed cpp26 skill's `scripts/cppe.py doctor`
on the exact compiler; prefer the newest compiler that verifies the required
features. See `cppe.toml` for additional required capabilities.

Preserve module boundaries and explicit ownership. Validate external input with
ordinary runtime logic; contracts document internal preconditions. Build and run
the tests in Debug and Release. Run sanitizers on a supported Linux toolchain.
Do not infer performance from language choice: measure representative workloads.

If a feature is missing, report the failing probe and propose a newer toolchain.
Do not lower the language standard or introduce headers/macros as a silent fallback.

# Project contract

Use C++26, named modules and `import std;`. Keep application sources free of
preprocessor directives. Run the installed cpp26 skill's `scripts/cppe.py doctor`
on the exact compiler; prefer the newest compiler that verifies the required
features. See `cppe.toml` for additional required capabilities.

Use explicit trailing return types for named functions. The entry point uses
`auto main(...) -> int`, with no redundant final `return 0;`: only main has the
implicit zero-success rule. Keep error and computed-result returns, and return
values normally from other non-void functions. Use fixed-width integers where the
data contract needs them; do not substitute them blindly for required API types.
Name template parameters by role (`Element`, `Range`, `Callable`, `Enum`,
`ValueTypes`, `Capacity`) and use the standard concepts matching their actual
requirements. Review views, forwarding and casts for ownership/lifetime/range
errors; modern syntax alone does not prevent them.

Preserve module boundaries and explicit ownership. Validate external input with
ordinary runtime logic; contracts document internal preconditions. Build and run
the tests in Debug and Release. Run sanitizers on a supported Linux toolchain.
Do not infer performance from language choice: measure representative workloads.

If a feature is missing, report the failing probe and propose a newer toolchain.
Do not lower the language standard or introduce headers/macros as a silent fallback.

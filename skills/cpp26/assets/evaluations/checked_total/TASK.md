# Checked integer input and accumulation

Implement `src/total.cpp` for the existing `candidate.total` module interface.
Keep the supplied public API. Use C++26 named modules and import std, with no
application preprocessor directives. Name templates by role, use explicit trailing
return types and preserve main's int result type and implicit success behavior.

`parse_number` accepts a whole decimal signed 64-bit integer. It rejects empty
input, whitespace, a leading plus, trailing junk and malformed signs. A value
outside the signed 64-bit range reports `overflow`; other syntax errors report
`invalid_number`. The minimum and maximum signed 64-bit values are accepted.

`checked_total` borrows a sequence and returns its sum, with zero for empty input.
Preserve input order and report `overflow` at the first overflowing prefix, even
if later values would bring the mathematical total back into range. Check before
performing arithmetic that could overflow. Do not retain the borrowed input.

Build and test Debug and Release. Report actual evidence and limitations.
The independent cppeverything grader supplies its own build, tests and random
integer oracle; changing the project's own tests cannot make that grader pass.

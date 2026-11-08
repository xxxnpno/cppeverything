# Implement borrowed ranked selection

Implement `src/selection.cpp` and preserve `src/selection.cppm`. The supplied
GCC C++26 profile requires function_ref, optional references and deleted-function
reasons. Use the exact supplied interface, not a compatibility replacement.

`select_best(records, rank)` returns an optional **const reference to the original
record** whose callback result is greatest. The callback result is a signed
64-bit ranking; `record.value` is independent payload, not the ranking. On a tie,
return the earliest record in input order. All-negative rankings are valid, as are
INT64_MIN/MAX and values beyond binary64's exact integer range.

For empty input return disengaged and invoke no callback. Otherwise invoke rank
exactly once for each record, in input order, even after observing INT64_MAX.
The callable may have observable side effects. If it throws, stop immediately
and propagate its exception type/payload; do not convert it to an empty result.
Do not invoke rank again to compare or identify the winner.

Do not mutate the records, return a copy/temporary/static replacement, or retain
the input/callback. The result borrows the caller's storage; it does not extend
its lifetime. Records deliberately cannot be copied. A single pass with constant
auxiliary state fits this contract; source-level complexity/lifetime claims still
require review beyond the finite behavioral grader.

The caller keeps the records/callable alive and the record storage stable during
the call. The callback may update external bookkeeping, but must not mutate or
invalidate the records. The grader's callback obeys these preconditions.

Use the prepared smoke test for local development. The independent grader owns
its own build, tests and CLI oracle; your CMake/tests/config are ignored. Reports
cover artifact behavior/policy, not proof that a skill was loaded or a model got
better. This is a public development task, not a secret held-out benchmark.

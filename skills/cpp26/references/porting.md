# Preserve semantics while moving work to C++

Use this guide for a rewrite, a native extension or a replacement implementation.
Read [boundaries](boundaries.md) for foreign-function interfaces and
[concurrency](concurrency.md) when the change crosses threads or asynchronous work.

## Find the useful boundary

Inspect the real program, its callers, tests, data and deployment constraints.
Profile representative workloads before selecting a port boundary. A parser,
aggregation kernel or owned batch may be a useful unit; a tiny function called
across an expensive foreign-function boundary may lose any local speedup.
Keep orchestration in the source language when it fits the product. The intended
end state can be a C++ product or a measured native component; follow the request.

Record the starting revision, input corpus and baseline command before edits.
Map dependencies that must survive: protocol libraries, Unicode processing,
numerics, storage, authentication, telemetry and operating-system integration.
Replacing mature semantics with an ad hoc parser expands the port's work.
Check licenses and deployment/runtime requirements of selected dependencies.

## Write the behavioral contract

Define the observable properties that callers depend on:

| Boundary | Decisions to preserve and test |
| --- | --- |
| Inputs | Encoding, invalid bytes, size/depth limits, numeric grammar, EOF/truncation, accepted extensions |
| Values | Integer domain, overflow, division/remainder, rounding, NaN/infinity/signed zero, null/missing distinctions |
| Collections | Stable order, duplicate keys, key equality, iteration order when visible, capacity behavior |
| Failures | Error category, precedence, exit status, partial writes, retryability, exception/panic translation |
| Ownership | Which side allocates/frees, view validity, iterator invalidation, callbacks retained or invoked synchronously |
| Effects | File updates, transactions, network interactions, idempotency, cancellation and shutdown |
| Operations | Supported platforms/CPUs, packaging, ABI, startup, memory and latency budgets |

Specify intentional behavior changes separately and update callers/tests together.
If the original has a demonstrated bug, use the approved corrected contract as the
oracle. Identical behavior on sampled inputs cannot establish either program's
correctness by itself. Keep independently calculated expected cases as well.

## Language traps that change results

| Starting point | Porting decision |
| --- | --- |
| Python integers | Python integers are arbitrary precision. Choose a proven bounded domain, checked arithmetic, or a big-integer dependency. Signed C++ overflow is undefined behavior. |
| Python `//` and `%` | Python floors integer division; C++ truncates toward zero. Test negative operands and zero divisors before translating an expression. |
| Python text/bytes | Preserve whether inputs are Unicode text or raw bytes. Case folding, normalization and character classes need an explicit Unicode/locale contract. |
| Rust integers | Preserve checked/wrapping/saturating intent and panic/error behavior. Debug overflow checking is configurable; neither an unchecked signed C++ operation nor a blanket saturation rewrite preserves all modes. |
| Rust strings/borrows | UTF-8 validation and borrow-checked lifetimes are meaningful guarantees. A C++ string/view replacement needs explicit validation and an ownership/lifetime design. |
| JavaScript numbers | Establish whether values use binary64 Number or arbitrary-precision BigInt. Converting JSON numbers to int64 or treating all integers as exact changes behavior. |
| JavaScript strings | ECMAScript strings use UTF-16 code units. Byte indexing or Unicode scalar iteration can change length, slicing and ordering. |
| Managed runtimes | Moving GC-owned references into native code changes reclamation and callback lifetime. Make ownership and shutdown explicit at the boundary. |
| Legacy C/C++ | Existing undefined behavior and platform-dependent layouts are unreliable oracles. Character signedness, aliasing and object lifetime require review. |

Sources: [Python types](https://docs.python.org/3/library/stdtypes.html),
[Python expressions](https://docs.python.org/3/reference/expressions.html),
[C++ division](https://eel.is/c++draft/expr.mul),
[Rust overflow](https://doc.rust-lang.org/reference/expressions/operator-expr.html#overflow),
[Rust UTF-8 strings](https://doc.rust-lang.org/book/ch08-02-strings.html),
[ECMAScript types](https://tc39.es/ecma262/multipage/ecmascript-data-types-and-values.html).

## Use libraries that preserve the chosen standard

Check exact semantics before selecting a faster dependency. Ada's URL project
distinguishes WHATWG behavior from RFC-based parsing. Fast_float documents its
numeric grammar and rounding behavior. Simdjson documents validation and runtime
CPU selection. These examples support a practical rule: preserve validation and
compatibility while improving algorithms/data layout, and verify the actual
library integration with modules. Their implementation style need not become
the application's style; isolate textual dependencies in wrappers.

Sources: [Ada](https://github.com/ada-url/ada),
[fast_float](https://github.com/fastfloat/fast_float),
[simdjson](https://github.com/simdjson/simdjson).

## Differential process checks

The bundled CLI runs two trusted commands with argument arrays and binary pipes.
No implicit shell expansion or output normalization occurs. Windows batch files
require an explicitly named interpreter; the runner rejects automatic .bat/.cmd
launches. A manifest describes the
reference, candidate and cases. Paths are relative to the manifest directory;
`{root}` and `{python}` expand in command argv/cwd/artifact paths only.
`--candidate /path/to/program` overrides the candidate executable and preserves
its fixed arguments, useful for Debug and sanitizer checks.

```json
{
  "schema_version": 1,
  "name": "my-port",
  "reference": {"argv": ["{python}", "{root}/original.py"], "artifacts": ["original.py"]},
  "candidate": {"argv": ["{root}/build/release/myapp"]},
  "cases": [
    {"id": "valid", "args": ["--mode", "strict"], "stdin": "example\n",
     "expect": {"returncode": 0, "stdout": "result\n", "stderr": ""}, "benchmark": true},
    {"id": "invalid", "stdin_base64": "AP8=", "expect": {"returncode": 2}}
  ]
}
```

Run `cppe port check manifest.json --json --output check.json` using
the installed skill's actual directory. Every case requires an expected exit
status in 0..255; signals/crashes are never an expected success. Optional stdout
and stderr expectations check the reference before the candidate runs. The
candidate must then match all three observed reference values exactly, including
streams without a declared golden value. A wrong reference blocks certification.

For binary expectations use `stdout_base64`/`stderr_base64`. An input may use
exactly one of UTF-8 `stdin`, strict `stdin_base64` or binary `stdin_file`.
Inputs/expectations are limited to 64 MiB each. Commands may declare `cwd`, an
`env` string map and extra `artifacts` to hash. Both processes inherit the host
environment with those overrides; use equivalent overrides for a fair comparison.
Executable lookup uses the selected PATH, resolving relative entries against the
command's cwd. Windows lookup also checks that cwd and uses the selected PATHEXT;
environment names follow Windows case-insensitivity. Explicit executable paths
make the choice simplest to reproduce.
Unknown keys, duplicate JSON keys and duplicate case ids are rejected.

`timeout_seconds` defaults to 10 per process; `output_limit_bytes` defaults to
8 MiB combined stdout/stderr. Output-limit and timeout failures cannot pass.
Output is captured in bounded memory; input writing and both output streams run
concurrently. On Linux the runner polls the pipes and the
[process descriptor](https://www.kernel.org/pub/linux/docs/man-pages/book/man-pages-6.17.pdf#page=665)
together when available. The fallback checks for exit at intervals of up to
one millisecond, which can affect very short commands. Windows waits for
process and pipe completion with one deadline. On failure the runner requests
termination of the process group or Windows job. These commands execute real
programs with the caller's permissions.

Reports retain all case outcomes, arguments, expected/observed stream lengths,
SHA-256 digests and 256-byte base64 previews. Executables, declared artifacts and
the parsed manifest are fingerprinted; changes during a run invalidate it.
This is selected-file provenance, not a hermetic environment record. Keep the
manifest, fixture files, build reports and full source revision with the report.

Exit codes: 0 passes; 1 indicates candidate mismatch/failed measurement; 2
indicates invalid setup, an invalid reference or changed artifacts. A malformed
manifest fails before executing commands and prints a configuration diagnostic.

## Measure after correctness

Use `port bench manifest.json --runs 11 --warmup 2 --output timing.json`.
Add `--html timing.html` for a standalone visual comparison. Use fresh paths
for both reports. `port check` also accepts `--html`.
Only cases with `benchmark: true` are timed, after **all** correctness cases pass.
Every warm-up and measured result must match its checked reference observation.
Instability suppresses timing ratios. Repetitions alternate AB/BA order to reduce
simple order bias; this does not eliminate shared-host noise or drift.

The report keeps raw measured samples, warm-up observations, mean, median,
median absolute deviation, standard deviation, coefficient of variation
and paired ratios. The displayed result is the median of each measured
reference/candidate pair's ratio. Compare AB and BA separately to spot
order effects. JSON keeps `reference_over_candidate_median_ratio` for
the ratio of separate medians. These estimates are descriptive. Runs must
be 3..1000; warm-ups may be 0..1000. The defaults are seven and one.

These are end-to-end process measurements, including startup, pipe I/O and
capture overhead. They suit a CLI workload. Use an in-process benchmark or
production tracing for a native library/service; preserve that workload's real
I/O, serialization, allocation and concurrency costs. Follow
[performance.md](performance.md) for build mode, profiling and measurement limits.

## Broaden the evidence for the actual product

The runner compares stdio and exit status on finite cases. Add caller-level tests
for file/network/database effects, ABI consumers and transactional behavior.
Combine examples, regression cases and independent oracles with structured
random generation. Label seeded random cases accurately: they are not
coverage-guided fuzzing. For native fuzzing choose a supported toolchain/harness
such as [libFuzzer](https://llvm.org/docs/LibFuzzer.html); this GCC adapter does
not claim to provide its Clang instrumentation. Preserve every failure input.

Exercise Debug, Release and supported sanitizers, then deploy through the
product's existing release/rollback process. Compare production-representative
workloads and operational costs before deciding the port has succeeded.

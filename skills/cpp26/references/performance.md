# Establish performance instead of assuming it

First define the user-visible workload: throughput, p50/p95/p99 latency, memory,
startup, energy or build time. Preserve correctness and input validation when
comparing implementations. C++26 syntax and modules alone do not predict a win.

Use a Release build and a representative data set. Measure a baseline before
editing, record CPU/OS/compiler/library/flags, warm-up policy, sample count and
distribution. Keep I/O, data generation and allocations outside a timed kernel
when they are not the workload. Make the result observable so the compiler cannot
delete the work. Report dispersion and raw measurements, not just a best run.

Profile first. Investigate algorithmic complexity, data locality, allocations,
contention and unnecessary work before low-level tuning. Evaluate PGO/LTO or
target-specific code only with separate build profiles and representative inputs.
Avoid global `-march=native` for portable distributed binaries. Do not enable
`-ffast-math` without an explicit numerical contract and correctness tests.

Run Debug behavior checks, Release behavior checks and appropriate sanitizers.
ASan/UBSan do not establish race freedom; use a separate TSan configuration for
concurrent code where supported. Sanitized timings are not production timings.
No measured speedup may be claimed when no meaningful benchmark has been run.

For a compiled hot function, [inspect its assembly](assembly.md) and check
the calling context. Use `asm bench` to time paired in-process calls and
`asm sweep` to compare alternative source files or whole-build GCC profiles
in isolated directories. Put the current profile first, choose a meaningful
minimum time saving before running, and use at least four rounds. Review the
trial order, the slowest round relative to trial zero, the two call orders
and the generated code. [Google Benchmark's interleaving guide](https://github.com/google/benchmark/blob/main/docs/random_interleaving.md)
explains why running all repetitions for one build first can distort the
comparison. This harness rotates and reverses the process order deterministically.
The example's fixtures test prefix overflow and
loop tails. Supply the actual product contract and representative inputs
before drawing conclusions about another workload.

For a complete CLI workload, `port bench` from [porting.md](porting.md) performs
correctness checks first, alternates paired command order and records raw samples
with fingerprints. It flags `order_reversal` when the AB and BA medians favor
different implementations. Repeat those measurements and investigate startup,
caching or system load. It measures process wall time including startup and pipe
capture. It does not measure peak memory, CPU cycles, kernel-only time or tail
latency under production load. In particular, interpreter startup may dominate a
small Python-vs-native CLI workload; identify that effect when interpreting it.

Use [Google Benchmark](https://github.com/google/benchmark/blob/44fe2bc08fd94dc07c531b8aa8c839e49f1314fc/docs/user_guide.md)
for a suitable in-process harness and
[Hyperfine](https://github.com/sharkdp/hyperfine) for broader process benchmarking.
The toolkit's paired runner deliberately couples each measurement with the
behavioral contract. It does not implement every facility of either project.
Treat raw measurements on shared CI as diagnostic evidence. Repeat controlled
measurements on the intended hardware before publishing a product speed claim.

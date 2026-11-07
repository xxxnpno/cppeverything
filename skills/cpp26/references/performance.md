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

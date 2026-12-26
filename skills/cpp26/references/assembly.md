# Optimize the code the CPU runs

Choose the objective first. Throughput on long buffers, latency for eight
items and size of a cold helper can favor different code. Record the target
CPU and minimum ISA, relevant input sizes and distributions, failure behavior,
compiler, flags and baseline. Profile the product to locate the hot path.
If it is dominated by allocation, data layout or I/O, address that first.

Use the [built CLI](../SKILL.md#build-the-toolkit) for `cppe` below.
Keep source and binaries local.
The inspector uses GNU objdump on x86-64 ELF and PE/COFF. It never runs the
artifact. Building and benchmarking execute project code, so use trusted
projects, variants and tools. These commands do not sandbox builds.

## Inspect a real function

```sh
cppe asm list build/release/app --filter total
cppe asm inspect build/release/app --symbol checked_total
cppe asm inspect after/app --symbol checked_total --baseline before/app --output reports/diff.json --html reports/diff.html
```

Use the actual filename, including `.exe` on Windows. The selector prefers an
exact demangled name, then a unique case-sensitive substring. Quote the full
name for overloads, module suffixes and compiler clones. If names still clash,
inspect a single object. With inlining, identical code folding, LTO or stripped
symbols, inspect a named caller or the unstripped linked image from that build.
A separate no-inline test can explain a transformation but changes the program.

On ELF, [GCC can partition unlikely paths](https://gcc.gnu.org/onlinedocs/gcc/Optimize-Options.html#index-freorder-blocks-and-partition)
into a separate symbol. A matching `.cold` or `[clone .cold]` fragment, including
numbered variants, belongs to its exact parent. The report's totals, mnemonic
checks, budgets and comparisons include these fragments. The combined
`code_sha256` covers the entry bytes followed by fragment bytes in symbol-name
order. `entry_metrics` and `entry_code_sha256` describe the entry range alone.
Each `cold_fragments` item has its own instructions, offsets and loop edges.
Sequences cannot cross physical ranges. `offsets` lists entry matches and
`cold_hits` identifies matches in each fragment. To model a loop in a cold
path, select its exact full symbol. Other clones and overloads still require
an unambiguous selector.

`--baseline-symbol` alone compares two functions in one binary. With
`--baseline` it selects the old name in another binary. Keep target, ABI and
flags fixed for a source comparison. Verify the linked image after changes
to translation units, visibility or LTO. A relocatable object can contain
unresolved calls and addresses. Static archives need an individual object.

Read the branch targets and follow the common path. Look for repeated
work, calls, division, copies, spills, scalar tails or vectorization guards.
Confirm the reason with the compiler and callers. A stack access can also be
an argument or local, a conditional move can extend a dependency chain, and
wider SIMD may lose on tiny inputs. Investigate before rewriting the source.

| Observation | Experiment | Correctness check |
| --- | --- | --- |
| Per-element sign tests before a checked sum | Try C++26 `::ckd_add` from `std.compat` | Both signs, extrema, intermediate overflow followed by cancellation |
| Division inside a loop | Check if a divisor really is constant or loop invariant | Zero policy, signed division and rounding, quotient and remainder |
| Unexpected calls or copies | Inspect the caller, ownership and inlining remarks | Lifetimes, aliasing, side effects and exception order |
| Missed vectorization | Inspect GCC vectorizer remarks, try a contiguous representation | Aliasing, misalignment, short lengths, tails, floating-point order |
| Large unrolled code | Compare shorter and longer inputs under multiple profiles | Verify leftover elements and early exits |

For unfamiliar techniques, consult the relevant compiler and library sources,
then search for a comparable implementation and its tests on GitHub. Check
the exact revision, license, preconditions, CPU and compiler. Treat it as a
hypothesis. Reproduce the change with the project's API and independent oracle.
Never send private snippets or binaries to an online compiler without permission.

## Check code generation

```sh
cppe asm inspect build/release/app --symbol checked_total --sequence add,jo --forbid call
```

These are example checks for a known compiler and target. Choose checks
that express a real constraint. Use exact lowercase mnemonics. Two generic
prohibitions also cover width-specific and far forms. `--forbid call` rejects
calls such as `callw` and `lcall`. `--forbid jmp` covers unconditional jumps
including `jmpw` and `ljmp`. Positive requirements remain exact.
`--sequence OP,OP` checks adjacent instructions in disassembly order. It cannot prove the path executes. All three are repeatable.
`--max-bytes`, `--max-instructions` and `--max-branches` apply to the candidate
only. Branch limits count conditional branches. The same options work with
`asm bench` and `asm sweep`. The CLI withholds timings if a linked candidate
fails a check, preserves its disassembly and reports the failing rule.

```sh
cppe asm bench ../sum-lab --sequence add,jo --forbid call --max-branches 3
```

Use these particular checks only for a target where this instruction
sequence is required. Other correct lowerings exist.

The JSON preserves artifact and selected-code SHA-256 values, tool identity,
instruction bytes, offsets, mnemonic counts, direct back edges and the
candidate-minus-baseline delta. The text diff normalizes direct targets
inside the selected symbol. The comparison strips common leading and trailing
instructions before aligning the middle. If that still requires over four
million table entries, `comparison.diff_complete` is false. In this case
`comparison.diff` contains a notice, and HTML shows both functions without
highlighting individual changes. The counts, hashes and guards still use
the full functions.

Named local labels can belong to the same function. The decoder uses declared
symbol sizes when available. Linked
Windows x64 images often omit those sizes. For an exact match to the entry
address, the decoder uses the [PE unwind table](https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64#struct-runtime_function)
from GNU objdump's private headers. It keeps in-range NOPs, excludes alignment
after the range and checks for conflicting instructions. A function without
an entry, such as a leaf or a relocatable COFF function, uses disassembly
boundaries. In that case the decoder can separate unreferenced trailing
alignment NOPs after a return or jump. Inspect `extent_source` in the JSON
for the method used. Review callees, ambiguous padding and split code on
other toolchains. A single unwind range need not cover a split procedure.
Stripped images, truncated output and decode errors fail closed.

Each `back_edges` entry includes `metrics` for the static range from the branch
destination through the last byte of the branch. Both offsets are links in
the HTML report. Use these counts to find a small loop in a large function.
Ranges can overlap, include early exits or cover code skipped on the common
path. A backward jump alone cannot establish that the region is a hot loop.

## Compare implementations on real inputs

```sh
cppe asm example ../sum-lab
cppe verify ../sum-lab
cppe asm bench ../sum-lab --runs 21 --warmup 4 --output reports/paired.json --html reports/paired.html
cppe asm sweep ../sum-lab --output reports/profiles.json
```

The example uses the actual starter implementation. `src/baseline.cpp` keeps
the earlier manual bounds checks. A separate native generator uses unsigned
arithmetic and sign bits to build 512 expectations covering sign changes,
cancellation and tails. The integration suite recomputes every expected
prefix using arbitrary-precision Python integers. Three cases are timed. The candidate must preserve the first failing prefix.
The report includes the actual compile commands and a preview of the GCC
vectorizer remarks for each source (up to 32 KiB and 100 lines). The scalar dependency here is meaningful. A fast reordered sum
with different overflow semantics fails the task.

`asm bench` runs Release verification and inspects both functions in the
linked `cppe_bench` executable. Use `--cxx` and a fresh `--build-dir` for a
different compiler. Keep the build directory outside `src/` and `tests/`.
The benchmark checks every file there for changes during the run.
The harness checks every case before timing.
Timing requires one executed, passing `kernel_contract` test and no skipped or
disabled tests. The CLI checks the lab files, executable and compilation
database against the verified build. Replacing a source with an older timestamp
cannot silently reuse a different verified implementation.
It reports the addresses of both call targets relative to a shared function.
The CLI checks these offsets against the linked symbols. Swapping names,
changing the workload or modifying the binary invalidates the run.
Both arms run in the same process, alternating AB/BA. They use separately
compiled functions with LTO disabled for this experiment. The harness keeps
input setup, result buffer allocation, I/O and validation outside the timed
interval. Each side keeps its own result slots across warmups and samples.
Calls, their allocations and replacing previous results are timed. Every
result, including warm-ups, is checked.
Inspect the caller if optimization could hoist or eliminate repeated work.

The A/B column is the median of paired baseline/candidate times. Above one
favors the candidate. The JSON retains raw batch nanoseconds, order, calls,
median ns/call and median absolute deviation (MAD). Inspect noise and order
effects. If the two order medians favor opposite implementations, the report
flags `order_reversal`. Repeat close results on an idle deployment system. Run the actual
product workload too. Neither a shared CI run nor a scheduling estimate is
a release speed threshold. Use `verify --sanitize` on supported Linux for
correctness separately.

### Try alternatives without editing the original

```sh
cppe asm sweep ../sum-lab --profile release --profile O2 --profile O3 --rounds 6
cppe asm sweep ../sum-lab --variant ../sum-lab/variants/group4.cpp --variant ../sum-lab/variants/group8.cpp --rounds 6 --min-gain 3 --output reports/sources.json --html reports/sources.html
```

The generated alternatives process four or eight values at a time, checking
each addition in order, then use the starter's scalar loop for the tail.
The compiler can expand the fixed-size body. Compare the short and long
cases separately and look at the increase in linked code size. The command
above includes the original implementation as trial zero.

A variant replaces the whole candidate implementation unit (`src/total.cpp`
by default) inside a fresh temporary copy. Keep the module interface and all
required definitions. Repeat `--variant` to try more files. Relative variant
paths start at the calling directory. To change the destination, set `--source`
to the project-relative `src/name.cpp` path, using forward slashes even on
Windows. Exactly one recorded object
must compile that file and define the full measured function name. The sweep
asks [GNU ld for a cross-reference table](https://sourceware.org/binutils/docs/ld/Options.html#index-_002d_002dcref)
in each temporary build. It checks which file actually provided the symbol.
For a static library it uses [GNU ar member offsets](https://sourceware.org/binutils/docs/binutils/ar-cmdline.html)
to compare the archived bytes with the selected object. Use a regular archive
in the trial build or a directly linked object. Thin archives, ambiguous
members and missing map evidence block timing. Inspect `source_evidence`
for the defining file, object hash and map hash. Commands are parsed with platform
quoting rules. A quoted `"-O0"` can cancel optimization, and opaque compiler
response files block timing. The sweep copies `src/`,
`tests/`, `workload.txt`, `benchmark.cmake`, `CMakeLists.txt` and `cppe.toml`.
Use ordinary directories under `src/` and `tests/`. A nested directory
symlink, Windows junction or special file can make a temporary copy differ
from the source tree, so the benchmark rejects those inputs. Keep the
harness self-contained or adapt external dependencies first.

A sweep needs at least two distinct source/profile combinations. With
variants, the default is the project's Release profile. Otherwise the
sweep tries `-O2`, `-O3`, `-Os` and `-O3 -funroll-loops`. Explicit profiles
apply to the whole C++ build, including the baseline, harness and module
producers. Use `--profile native` only for a host-specific experiment. It
adds `-march=native -mtune=native` to `-O3` and can require instructions
unavailable on deployment machines. Evidence includes failures. Compare only passing trials. The
grouping uses identical instruction bytes. Check calling context separately.

### Read a sweep

Trial zero uses the original source with the first requested profile.
List `--profile release` first to compare against your current Release build.
The default flag-only sweep starts with O2. The tool finishes all build attempts
before the timed phase. Only passing trials enter that phase. Each round visits the eligible builds
in separate processes. The second round reverses the order of the first.
Every new pair rotates the starting position. A failure at any point discards
all timing from that build. The JSON records `round_order` using trial indices.

Use `--rounds 1` without `--min-gain` to explore without a recommendation.
The default is four rounds. For repeated comparisons choose an even number
from 4 to 20.
`--runs` and `--warmup` apply to **each** round. Each workload keeps the raw
samples, process medians and pooled statistics. Inside a process, A and B
remain the independent baseline and the candidate. Their ratio answers a
different question from the one below.

The `selection` section compares **candidate against candidate** across
builds. For each workload and round, compute the time saved as
`100 × (original − alternative) / original` using median nanoseconds per call.
Positive values favor the alternative. The rule requires a strict improvement
of at least `--min-gain` percent (integer 0–99, default 3) in every round.
It also checks the saving between the medians of all measured samples.
Within each call order (AB and BA), **both** the median of the per-round
percentage savings and the saving between the pooled medians must pass.
For example, four BA savings of 10%, −1%, −1% and 10% have a median of
4.5%. If the pooled BA median rises from 10,000 to 10,100 ns, the change
is order-sensitive and fails. The decision uses the values before display
rounding. The calculations use batch medians before dividing by the
common call count so an exact 3% saving remains eligible. Byte-for-byte
copies of the same source share one trial per profile under the first path.
Code with the same instruction bytes as trial zero never qualifies. This
rule is a screening heuristic. It provides no statistical confidence bound.

Among qualifying changes, `preferred_trial` favors the largest worst-round
saving, breaking equal margins by smaller code size and then trial order.
Zero keeps the original. `all_workloads` lists alternatives that cleared the
rule on every timed input. An empty list can mean different inputs favor
different builds. A failed trial zero blocks the comparison. Confirm any
choice using representative data and several independent runs on the target.

For each workload, `tradeoffs` lists the passing builds on the size/time
Pareto frontier. It keeps a build if no other trial is both at least as fast
and at least as small with one strict improvement. Exact ties remain. Order
is by code bytes, and `trial` is a zero-based index into `trials`. Results
use the measured median ns/call and include the median absolute deviation.
Trials run separately, so noise alone can move a build on or off the list.
Remeasure promising candidates against a fixed reference before choosing.
No profile is installed or applied globally.

### Adapt the harness

Keep the independent baseline, fixtures and tests fixed when trying a new
implementation. Replace the two functions, their module declarations, and
`src/workload.cppm` for a new API. This adapter defines the owned test input,
expected result, parser and callable pair. Each side returns a default-constructible,
assignable value that can be stored in a vector and compared to the same independent expected result.
The value types can differ. The harness gives each side its own buffer so
one implementation never pays for destroying the other's result. Include
allocation and assignment in your interpretation if they occur inside
the kernel or its return path. Use a different harness for mutating state,
callbacks, multithreaded work or large outputs that would distort the cost. Update CMake and the two symbol
selectors under `[benchmark]` in `cppe.toml`. Check each timed function in
the disassembly. Keep the anchor and address checks intact.

Each UTF-8 line in `workload.txt` starts with `id calls elements` and a
workload-specific payload of at least one field. The sum adapter expects an integer or `overflow`
followed by exactly that many signed integers. Use zero calls for check-only
cases and positive counts for timed cases. Include at least one timed case.
IDs must be unique and match `[A-Za-z0-9._-]+`. Calls and elements are each
capped at one million per row. Pick batches long enough
to dominate clock noise. The CLI accepts 3–1000 measured pairs and 0–1000
warm-ups. Input and binary fingerprints cover selected files, not a hermetic
environment. The harness is a development tool, not an adversarial grader.

## Optional LLVM scheduling model

First inspect the reported back edges, then explicitly select a simple one.
For example, on a build where the checked loop is back edge 1, use

```sh
cppe asm inspect ../sum-lab/build/release/cppe_bench --symbol checked_total --loop 1 --mca-cpu skylake
```

Pass `--llvm-mca PATH` if needed. The model repeats the selected path 100
times, treating conditional exits as untaken and the final branch as the
loop edge. It rejects internal jumps, calls, traps, system transfers and branches
whose prefixes would be lost during modeling. It also rejects repeated string
operations such as `rep movsb` because LLVM can omit their implicit repetitions.
Check the recorded input and verify that the target CPU supports its instructions.
`--mca-cpu` selects a scheduling model without validating ISA support.
In `model.instructions`, match each byte offset to the linked listing. Inspect
the micro-op count, latency and reciprocal throughput in cycles per independent
operation. Look for an expensive operation on a dependency chain or repeated
loads competing for the same resources. `model.resources` lists average cycles
per iteration on each active resource, busiest first. Resource usage can
overlap. Adding the rows together does not predict elapsed time. Check the
hardware counters and measure real inputs before choosing an implementation.
Do not model a whole multi-path function as one loop.

Global options for these commands include `--objdump PATH`, `--timeout`
per subprocess, `--json` and `--output NEW_FILE`. The last two apply to
list, inspect, bench and sweep. Choose a new filename to preserve prior
evidence. Add `--html NEW_FILE` to inspect, bench or sweep for a standalone
offline report. Open the disassembly to follow branch targets, hover for
instruction bytes and expand each measurement to see the raw batches.
JSON contains paths, flags and diagnostics. Review before sharing.

Exit 0 means the requested checks passed, 1 signals a failed check
or no list matches, and 2 signals a configuration or infrastructure problem.
Check the actual diagnostic and stage before attributing a failure to code.

## Primary references

- [GNU objdump](https://sourceware.org/binutils/docs/binutils/objdump.html) and [GCC optimization reports](https://gcc.gnu.org/onlinedocs/gcc/Developer-Options.html#index-fopt-info)
- [GCC optimization flags](https://gcc.gnu.org/onlinedocs/gcc/Optimize-Options.html) and [LLVM's scheduling model](https://llvm.org/docs/CommandGuide/llvm-mca.html)
- [Google Benchmark on optimizer effects](https://github.com/google/benchmark/blob/44fe2bc08fd94dc07c531b8aa8c839e49f1314fc/docs/user_guide.md#preventing-optimization) and [LLVM FileCheck](https://llvm.org/docs/CommandGuide/FileCheck.html)

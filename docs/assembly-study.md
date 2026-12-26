# Which C++ changed the machine code?

We used the native toolkit to rebuild itself and inspect two changes. For a
checked sum, GCC could use the processor's overflow flag directly. For the
toolkit's own linter, a single lexical scan replaced repeated regex searches.
We kept a compact sum and a table-driven scanner. The [raw paired
samples](assembly-samples.json) include both platforms, the two source
revisions, linked function sizes and code hashes.

These are two environments on **one x86-64 machine**. Windows used GCC
16.2.0 from MSYS2, CMake 4.4.2 and GNU objdump 2.46. Linux ran in WSL with
GCC 16.2.0, CMake 4.4.4 and GNU objdump 2.44. The primary comparisons used
Ninja and C++26 Release builds at `-O3` without target-specific tuning. The
sum harness disables LTO. Both sides used the same compiler and flags in
each comparison. The host was shared and cores were unpinned.

For each workload we excluded four warm-up pairs, then alternated AB and BA
for 32 pairs. Times below are separate medians. Speedup is the median of
the **paired** A/B ratios, which can differ from the ratio of the two medians.
A win means B finished sooner. The reports flag a change of winner between
orders. No timing threshold runs in CI.

## Preserve the first overflow

The original loop tested two signed bounds before adding each value.
The [new implementation](../skills/cpp26/assets/starter/src/total.cpp) imports
`std.compat` and uses C++26 `::ckd_add`. An out-of-range prefix fails at once,
even if later values would bring the mathematical sum back into range.
A reduction that changes the addition order can change this result.

| Linked function | Instructions A → B | Bytes A → B | Conditional branches A → B |
| --- | ---: | ---: | ---: |
| Windows sum | 39 → 21 | 132 → 76 | 6 → 3 |
| Linux sum | 31 → 16 | 104 → 43 | 6 → 3 |

Here is the Windows loop from the linked benchmark. Addresses are shown as
function-relative offsets. Both kernels remained callable and neither made
a call internally.

```asm
+0x20  add  r8,QWORD PTR [rdx]
+0x23  jo   +0x36
+0x25  add  rdx,0x8
+0x29  cmp  r9,rdx
+0x2c  jne  +0x20
```

We checked for adjacent `add,jo` in this build. GNU objdump showed the same
candidate bytes in the application and its benchmark. The pinned integration
test also checks for calls to both kernels inside loops between clock reads.
LLVM MCA 19.1.5 with `znver5` modeled one cycle of reciprocal throughput for
this five-instruction path with overflow untaken. It cannot predict the
elapsed times or branch mispredictions of the two programs.

| Workload | Baseline ns/call | Candidate ns/call | Speedup | Wins |
| --- | ---: | ---: | ---: | ---: |
| Windows short | 2.69 | 2.03 | 1.32× | 32/32 |
| Windows positive | 14,602.73 | 11,970.70 | 1.22× | 32/32 |
| Windows mixed | 159,794.14 | 11,933.20 | 13.32× | 32/32 |
| Linux short | 2.59 | 1.85 | 1.38× | 32/32 |
| Linux positive | 14,985.27 | 12,309.24 | 1.22× | 32/32 |
| Linux mixed | 170,984.62 | 12,289.73 | 13.78× | 32/32 |

The short input has eight values. The other inputs have 65,536 values,
positive or mixed-sign. Each sample covers 200,000 short calls or 128 long
calls. Every call writes a result, and every result is checked outside the
timed interval. The mixed-sign input makes the original sign-dependent
control flow especially costly on this host. We did not measure hardware
branch counters. The [harness](../skills/cpp26/assets/benchmark/src/measure.cpp)
uses 512 checked inputs in total, independently reproduced with Python's
arbitrary-precision integers in [integration tests](../tests/integration_assembly.py).

### Why keep the compact loop?

The generated `group4.cpp` and `group8.cpp` alternatives retain a checked
addition for each element. On the Windows build they took 108 and 155 bytes.
On Linux they took 91 and 107 bytes. Fixed groups helped the eight-element
case. The extra code bought little on either long input, so we kept these
as experiments in `asm example`. A workload dominated by short spans may
justify a different tradeoff.

The flag sweep produced identical bytes for `-O2` and `-O3` on both platforms.
On Linux, `-O3 -march=native -mtune=native` also produced those same bytes.
On Windows the smallest function in this sweep was 62 bytes at `-Os`.
Using `-O3 -funroll-loops` grew the function to 260 bytes on Windows and
232 on Linux. Each sweep rebuilds the entire project. Even when two kernels
are identical, the surrounding program, code placement and timing noise
can change the result. Inspect the hashes and rerun close contests in
one binary before acting on them.

## Optimize the plugin with the plugin

The baseline is the native implementation at `4b79ded`. The candidate is
`e4afab8`. We compared the same two Release binaries with `asm inspect`
and `port bench`. Both implementations had to match the expected stdout, stderr and status
before timing. We checked the linter's diagnostic behavior separately. The shipped
[scanner](../skills/cpp26/native/src/lint.cppm) shares a token stream and
uses a 256-byte classification table. The table costs data space. The
following counts cover just the selected code symbols. The compiler can
also inline them. Separate cold clones are excluded.

| Linked function | Instructions A → B | Bytes A → B | Conditional branches A → B |
| --- | ---: | ---: | ---: |
| Windows `word_byte` | 16 → 5 | 44 → 18 | 2 → 0 |
| Linux `word_byte` | 16 → 4 | 46 → 15 | 2 → 0 |
| Windows `sanitize_source` | 1232 → 1013 | 5481 → 4612 | 193 → 145 |
| Linux `sanitize_source` | 1058 → 982 | 4681 → 4399 | 168 → 146 |

| End-to-end strict lint | Baseline ms | Candidate ms | Speedup | Wins |
| --- | ---: | ---: | ---: | ---: |
| Windows 68 files | 90.37 | 30.31 | 3.02× | 32/32 |
| Windows larger files | 258.91 | 22.27 | 11.89× | 32/32 |
| Linux 68 files | 55.05 | 10.25 | 5.41× | 32/32 |
| Linux larger files | 222.99 | 11.22 | 19.91× | 32/32 |

The first corpus freezes 68 source files from `4b79ded`. The second uses
24 files with 700 generated fragments each. These process times include
startup, file I/O and pipe capture. They reflect all changes to the CLI,
including the scanner and file reader. A single helper's instruction count
cannot explain the whole change.

## Repeat the experiment with the current checkout

The tables record an earlier comparison. The commands below measure your
current checkout against the old baseline. For the historical candidate,
run them in a checkout of `e4afab8`. Starting with 0.7.0, instruction totals
also include matching GCC cold fragments. See the [tokenizer study](tokenizer-study.md)
for the newer comparison.

Build the [native CLI](../README.md#native-tools) from a full clone. Use a
fresh directory for each report set. The commands below use a POSIX shell.
Use `cppe.exe` and the actual executable paths on Windows.

```sh
cppe=./build/native/bin/cppe
"$cppe" verify . --build-dir build/self --build-type Release --timeout 900
cppe=./build/self/bin/cppe
"$cppe" asm example ../sum-lab
"$cppe" verify ../sum-lab
"$cppe" asm bench ../sum-lab --runs 32 --warmup 4 --forbid call --sequence add,jo --max-branches 3 --output reports/sum.json --html reports/sum.html
"$cppe" asm sweep ../sum-lab --variant ../sum-lab/variants/group4.cpp --variant ../sum-lab/variants/group8.cpp --runs 20 --warmup 4 --output reports/loops.json
"$cppe" asm sweep ../sum-lab --profile O2 --profile O3 --profile Os --profile unroll --profile native --runs 20 --warmup 4 --output reports/flags.json

old=$(mktemp -d)
git archive 4b79ded | tar -xf - -C "$old"
cmake -S "$old" -B "$old/build/native" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$old/build/native" --parallel 2
base="$old/build/native/bin/cppe"
"$cppe" asm inspect "$cppe" --baseline "$base" --symbol 'cppe::word_byte@' --forbid call --max-branches 0 --html reports/word.html
python3 tests/benchmark_lint.py --candidate "$cppe" --baseline "$base" --runs 32 --warmup 4 --output reports/lint.json --html reports/lint.html
```

Only try `native` when the binary can target the current host. On a different
toolchain, first inspect the instructions and adapt the optional guards.
Reproduce on the deployment hardware before choosing an implementation.
See the [assembly guide](../skills/cpp26/references/assembly.md) for profiling,
model limitations, source variants and a new workload adapter.

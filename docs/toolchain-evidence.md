# Recorded compiler evidence

Snapshot recorded **2026-11-08** for toolkit commit
`fdb31fca3fdf9adae0fa3addc2e84a76cad7df8f`. The
[machine-readable record](toolchain-evidence.json) preserves source/run identities,
recipe ids, flags and scope. Refresh the evidence when selecting a toolchain.

| Tested configuration | Successful recipes / catalog | CTest checks per profile | Evidence |
| --- | --- | --- | --- |
| GCC 16.2.0, Linux x86-64 official image | 18 / 22 | 22 | [Pinned release CI](https://github.com/xxxnpno/cppeverything/actions/runs/42420722071) |
| GCC 17.0.0 development, Linux x86-64 source build | 19 / 22 | 23 | [Official-source trunk run](https://github.com/xxxnpno/cppeverything/actions/runs/42420722082) |

Both configurations passed Debug, Release and ASan/UBSan combined-feature builds,
then the 74-case ledger corpus and its compiled ordering/partial-output controls
from that toolkit revision. The required profile includes reflection/contracts;
every recipe is tested with the combined required flags. Import std and a named
module across translation units are also prerequisites.

The development compiler was built from
[gcc-mirror/gcc df809a029f522bc22265ad5ec0eb98f46421030e](https://github.com/gcc-mirror/gcc/commit/df809a029f522bc22265ad5ec0eb98f46421030e).
Its exact `trivial_union` recipe additionally passed. `execution`, `hive` and
`inplace_stop` remained unavailable in that configuration. Read the saved probe
diagnostics before concluding why a facility failed. Each success establishes
its exact sample, not complete implementation of a paper/standard or a speedup.

These results do not include the later v0.4 native-library example or its expanded
76-case corpus. That layer has separate release/latest CI evidence. The source
build is configured for this target and disables bootstrap/multilib; its results
do not certify other architectures or prove the absence of compiler bugs.

To reproduce the compiler, use the recorded source SHA in the trunk Dockerfile's
`GCC_REF` argument, then the recorded toolkit commit and
`tests/integration_compiler.py --sanitize`. See the
[trunk guide](tooling.md#testing-gcc-trunk) for build cost and artifact locations.

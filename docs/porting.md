# A port you can inspect, test and measure

The ledger case study supplies a complete Python-to-C++ CLI replacement:
source, an explicit [contract](../skills/cpp26/assets/ports/ledger/CONTRACT.md),
named modules, a Python baseline and generated behavioral cases.

For an in-process component with C/Python/C++ consumers, use the
[native-library extension](native-library.md).

## Run it

[Build the CLI](../README.md#native-tools) and use Python 3.11+ for the
reference application. Run from the toolkit repository.

```sh
./build/native/bin/cppe port example ../ledger --agent codex
./build/native/bin/cppe verify ../ledger --output reports/ledger-debug.json
./build/native/bin/cppe verify ../ledger --build-type Release --output reports/ledger-release.json
./build/native/bin/cppe port check ../ledger/port.json --json --output reports/ledger-check.json
./build/native/bin/cppe port bench ../ledger/port.json --runs 11 --warmup 2 --json --output reports/ledger-timing.json
```

`--agent` is optional and installs the self-contained skill locally. The
destination must be empty. The copied skill includes this entire workflow.
On a supported Linux configuration also run:

```sh
./build/native/bin/cppe verify ../ledger --sanitize --output reports/ledger-sanitizer.json
./build/native/bin/cppe port check ../ledger/port.json --candidate ../ledger/build/debug-sanitize/cppe_ledger --output reports/ledger-sanitizer-check.json
```

On Windows the executable ends in `.exe`; the generator selects that spelling.
`--candidate` overrides the executable for Debug or instrumented checks without
rewriting the manifest or its fixed arguments.

## What the example establishes

The programs aggregate a bounded account/amount byte stream in stable account
order. They validate grammar, numeric range, per-account prefix overflow,
distinct-account capacity and input size. Invalid input produces no partial
success output. The contract defines error precedence and byte-level I/O.

| Cases | Purpose |
| --- | --- |
| 33 explicit edges | Empty input, encoding/grammar failures, CRLF/control bytes, full-width/precision outputs, precedence and limits |
| 40 generated valid cases | Independently calculated balances/order with seed 261107 |
| 3 sized workloads | 100, 10,000 and 50,000 records with independently calculated results |

Every case declares expected exit status and both output streams. The runner
checks the Python reference against these expectations before comparing C++.
These are finite cases, not full equivalence proof or coverage-guided fuzzing.

The C++ module borrows input while summarizing, then returns owned account names.
A test destroys input storage before inspecting the result. Output is staged
until parsing succeeds. A platform module has separate Unix and Windows
implementations; only the Windows CRT adapter uses required textual headers.

## Check the checker

```sh
python tests/integration_porting.py --sanitize --output reports/porting-controls.json
```

This script owns a generated project and performs real builds/executions. It
verifies Debug, Release and optional Linux ASan/UBSan, runs the 76-case contract
against every profile, and collects paired Release samples. It then rebuilds
two mutations: reversed output ordering and partial stdout on errors. Both
compile and must fail differential checking. Finally it restores/rebuilds the
correct implementation and confirms a pass. It makes zero model calls.

## Interpret measurements

All correctness cases must pass before only the three selected workloads are
timed. Every warm-up and sample is checked. Repetitions alternate AB/BA order.
Reports keep raw observations, samples, dispersion and selected-file
fingerprints. Failed checks, unstable outputs or changed artifacts suppress
timing ratios. CI uploads the nested reports and has no speed threshold.

The displayed ratio is the median of paired reference/candidate times.
JSON retains the separate ratio of medians for compatibility. Add `--html`
with a new filename to inspect the raw pairs offline.
It includes startup, pipe I/O and capture overhead. Interpreter startup may
dominate small CLI comparisons. These numbers do not predict an in-process
extension's speed or a service's tail latency. No peak-memory, energy,
statistical-significance or universal language claim is made. Repeat controlled
measurements on representative inputs and target hardware.

## Apply it to your software

Use the [agent porting guide](../skills/cpp26/references/porting.md) to choose
a real boundary and write a manifest. Keep full fixtures, revisions and build
profiles with reports. Extend caller tests for file/network/database effects,
bindings and lifecycle; the CLI runner compares stdio and exit status only.
See [native boundaries](../skills/cpp26/references/boundaries.md) and
[concurrency](../skills/cpp26/references/concurrency.md) when relevant.

[porting-research.json](porting-research.json) records the inspected primary
sources and design decisions. No parser, benchmark framework or skill corpus
was copied into this original implementation.

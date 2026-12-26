# Port a component while preserving its Python application boundary

`port example --library` builds on the ledger case study with a C++26 shared
library, a five-function C ABI, a typed Python binding and an independent C11
consumer. The complete [ABI contract](../skills/cpp26/assets/ports/native_ledger/NATIVE_CONTRACT.md)
defines ownership, error precedence, output buffers, concurrency and release.

## Try the complete example

```sh
./build/native/bin/cppe port example ../native-ledger --library --agent codex
./build/native/bin/cppe verify ../native-ledger --output reports/native-debug.json
./build/native/bin/cppe verify ../native-ledger --build-type Release --output reports/native-release.json
./build/native/bin/cppe port check ../native-ledger/port-native.json --output reports/native-check.json
./build/native/bin/cppe port bench ../native-ledger/port-native.json --runs 11 --warmup 2 --output reports/native-timing.json
```

The Python application needs Python 3.11+ and the supported GCC/libstdc++ module installation,
CMake 4.4.x and Ninja. The library requires verified `function_ref` and `checked_add` support.
`--agent` is optional. No binding framework or third-party Python package is needed.
The generated README also shows direct Python use. The original standalone C++
CLI remains available through `port.json`.

## Architecture and ownership

The C++ ledger module owns parsed results. Its implementation uses local views
while parsing, then materializes account names before input can disappear.
The C wrapper transfers a result through an opaque handle and provides a matching
release operation. Every output row is copied into caller-owned storage. C++
containers, RTTI and exception objects do not cross the C ABI.

The exception adapter accepts a borrowed C++26 `function_ref`, invokes it
synchronously and translates bad_alloc/other exceptions. Tests deliberately throw
allocation, standard and non-standard exceptions through that adapter; they do
not exhaust machine memory. The C header and wrapper are explicit interoperability
exceptions to the application's module/preprocessor policy.

The Python binding declares every foreign signature, keeps pointer-width and
int64 values intact, and retains the library for each handle's lifetime. It creates
the Python owner before requesting native allocation. Context management performs
deterministic cleanup; Python close is idempotent. A lock protects the entire
read/close sequence because CDLL calls release the GIL. Returned Python rows own
their strings/integers and remain usable after native close.

The C API still requires valid live handles and buffers. A stale/forged address
cannot be made safe by null checks. Its caller must synchronize destruction with
all uses. The binding implements this protocol for its own objects.

## Build and deployment evidence

GNU Windows .def and Linux ELF version scripts restrict exports to five C
functions. Integration tests inspect the actual binary through the selected
toolchain's objdump/nm. The Windows development build stages available compiler
runtime DLLs beside the library, and the Python loader adds that directory through
os.add_dll_directory. Product packaging still needs its own dependency/platform
verification; this example supplies a build-tree consumer, not a binary wheel.

Mixed C/C++ targets apply experimental C++ flags only to C++ translation units.
An integration profile requires reflection/contracts as well as function_ref,
builds the real C consumer, and checks emitted C/C++ compile commands.

## Validate behavior and the checker

```sh
python tests/integration_native.py --sanitize --output reports/native-controls.json
```

On Windows omit `--sanitize`; that sanitizer profile is verified on Linux.
Each normal/instrumented profile runs six CTest targets: domain behavior, C11
consumer, C++ consumer, exception adapter, function_ref and the Python binding suite. The latter
has nine test methods and runs all **76** independently expected corpus cases
in-process, recording every case id/outcome in `native-binding.json`.

The Debug regression changes the ABI version expected by `tests/c_consumer.c`
from 1 to 2 while preserving the file size and modification time. It checks
that `verify` detects the changed content, rebuilds cleanly and reports
`native_c_consumer` as the only failing CTest. Restoring the original source
and timestamp must restore the original input hash and pass all tests.

Linux loads the selected GCC's libasan before Python for the instrumented test.
Leak checking is disabled for that Python-host test to exclude interpreter
allocations. The complete corpus also runs through the C ABI's C++ client with
native leak checking enabled. A compiled no-release mutation must produce a real
LeakSanitizer diagnostic, then the restored library must pass again. This layer
does not run TSan or establish race freedom.

Integration also checks the complete Python CLI consumer against the baseline,
collects paired Release samples, then rebuilds two wrong libraries: one reports
an incompatible ABI version; the other truncates balances to int32. Both must
compile and be rejected. The correct library is restored, rebuilt and rechecked.
Full-width output and ±(2^53+1) golden cases guard against narrowing and floating
intermediates. A build or sanitizer pass alone cannot establish numeric behavior.

## Interpret timing at the real boundary

The native manifest compares a Python baseline with a Python process using the
native component. Both include Python startup; the candidate includes DLL loading,
input transfer and per-account foreign calls. Small batches may lose to boundary
overhead. These are complete process measurements, not isolated kernel timings.
The [porting guide](../skills/cpp26/references/porting.md) explains raw samples,
paired order, output stability, fingerprints and finite-case limits.

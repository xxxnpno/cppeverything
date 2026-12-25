# A Python application with a C++26 native component

This project retains the Python application boundary and moves bounded ledger
work into a C++ library. Read the generated `CONTRACT.md` for domain semantics and
[NATIVE_CONTRACT.md](NATIVE_CONTRACT.md) for the C ABI and lifecycle.

From the toolkit repository (or its installed skill entry point):

```sh
./build/native/bin/cppe verify <project>
./build/native/bin/cppe verify <project> --build-type Release
./build/native/bin/cppe port check <project>/port-native.json --output reports/native-check.json
./build/native/bin/cppe port bench <project>/port-native.json --runs 11 --warmup 2 --output reports/native-timing.json
```

The native manifest compares the Python baseline with a Python CLI using
`binding.py` and the Release library. Both include Python startup; the candidate
also includes native-library loading, marshalling and per-row calls. Measure
representative batch sizes before drawing a conclusion. The original standalone
C++ CLI remains available through `port.json`.

Example Python use after building:

```python
from binding import NativeLibrary

library = NativeLibrary("build/release/libcppe_ledger_native.so")
with library.open(b"account\t42\n") as ledger:
    rows = ledger.items()
assert rows == [("account", 42)]  # Python rows own their data after close.
```

On Windows use `build/release/cppe_ledger_native.dll`. CMake stages available
compiler runtime DLLs beside it. `include/cppe_ledger.h` is consumed by the real
C11 test; `.def`/ELF export maps limit the public ABI to five functions. C++ domain
code and the exception adapter use named modules and `import std`.

CTest runs the domain test, C/C++ consumers, throwing exception-adapter tests,
function_ref recipe and real Python binding suite. The latter includes all
76 independently expected cases and writes `build/<profile>/native-binding.json`.
Linux `verify --sanitize` also instruments the library and runs the Python suite
with the matching ASan runtime preloaded. Python-host leak checking is disabled
for that one test; C/C++ sanitizer tests retain their normal behavior.

`port-cpp-consumer.json` exercises the same C ABI through a C++ RAII client.
Integration runs its complete corpus under native leak checking and rejects a
compiled close function that deliberately does not release its handle.

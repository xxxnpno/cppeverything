# cppe_demo

C++26 named modules with no preprocessor directives in application sources.
The sample parses signed integers. It uses C++26 `::ckd_add` from
`import std.compat` to reject the first overflowing prefix, even if a later
value would bring the total back into range. Verify the `checked_add` recipe
on the target compiler before relying on this facility.

Requires GCC 16.1+ with matching libstdc++ modules, CMake 4.4.x and Ninja 1.11+.
Prefer the newest released GCC or a tested trunk build with the features you need.
These are the template's minimum requirements, not a recommendation to stay on old GCC.

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
cmake --preset release
cmake --build --preset release
ctest --preset release
```

For another compiler, configure a separate build directory with
`-DCMAKE_CXX_COMPILER=/absolute/path/to/g++`. Never reuse BMIs across compilers or flags.
The installed skill's `cppe.py verify . --cxx /path/to/g++` also probes capabilities
and enforces `cppe.toml`; direct CMake commands do not enforce that feature list.

The `sanitize` preset enables ASan/UBSan on Linux. Checks in the tests stay active
in Release. CMake's standard library module support remains experimental.

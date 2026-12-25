# Diagnose the cause before changing the design

Read `verification.json` from the selected build directory. Its stages are
source-policy, capabilities, build-profile, configure, build and test. A later
skipped stage has established nothing about that layer.

Compiler/build processes share the differential runner's bounded executor. A
timeout stops the process group on POSIX and attempts process-tree cleanup on
Windows, preserving partial diagnostics. Combined stdout/stderr above 8 MiB stops
the process and reports `output_limit_exceeded`; it is a failed execution, not an
unsupported-feature verdict. Saved diagnostics keep the first/last portions of
both streams within the display budget. Inspect the explicit timeout/output-limit
reason before attributing a failed probe to missing C++ implementation.

| Observed failure | Inspect | Appropriate next step |
| --- | --- | --- |
| Required recipe fails | Exact command, source URL, flags and first compiler diagnostic | Distinguish recipe misuse, missing implementation and package defects; test the proposed correction or another compiler |
| Standard module cannot be found/built | Matching GCC/libstdc++ installation and `libstdc++.modules.json` | Repair/select the matching package; do not replace import std with includes silently |
| Imported project module unavailable | Owning library, public `FILE_SET CXX_MODULES`, linked dependency | Let CMake/Ninja order the import graph; do not commit a developer's BMI |
| CMI built with different options/compiler | `cppe-profile.json`, artifact fingerprints and compile commands | Use a fresh build directory for the new profile |
| CMake experimental gate rejected | The exact CMake release's `Help/dev/experimental.rst` | Verify the gate/build recipe for that release; do not guess a UUID |
| print/contracts undefined references | Link command and selected GCC's `libstdc++exp.a` | Link the package's supporting archive where required |
| stdio macro absent after import std | Whether the name is a macro, such as stderr on some MinGW packages | Use a real exported interface such as std::cerr or an explicit platform boundary |
| Private module fragment rejected | GCC's documented module limitations | Keep the public interface and move implementation into a normal implementation unit |
| Contract checks disabled but invalid input accepted | The external input boundary | Add unconditional validation; changing contract semantics is not a validation fix |
| A Debug test passes but Release is untested | Actual build type, active checks and CTest output | Run Release behavior tests; do not rely on an assert macro removed by NDEBUG |

Source policy reports include style warnings as well as directive/header errors.
Review the rule's explanation before rewriting code. In particular `= delete`
declares an unavailable operation; it is not a manual deallocation expression.

The GCC documentation and dated feature catalog provide context, but an error is
not automatically "compiler lag". Preserve a small reproducer and exact compiler
identity before attributing a bug to the toolchain.

Primary references: [GCC modules](https://gcc.gnu.org/onlinedocs/gcc/C_002b_002b-Modules.html),
[GCC dialect flags](https://gcc.gnu.org/onlinedocs/gcc/C_002b_002b-Dialect-Options.html),
[libstdc++ linkage](https://gcc.gnu.org/onlinedocs/libstdc++/manual/using.html),
[CMake module support](https://cmake.org/cmake/help/latest/manual/cmake-cxxmodules.7.html).

## Link more than one real consumer

Compiling a module wrapper alone does not establish that it links with other
consumers. In this toolkit's native port, WinLibs GCC 16.1 MSVCRT and 16.2 UCRT
Debug builds emitted duplicate definitions for inline-function local statics in
standard-library templates, including format, variant access and regex helpers.
Use a small multi-unit reproducer and preserve the complete link diagnostic.

For the observed profiles, the native toolkit isolates header-based parsers
behind a separately compiled POD boundary, uses checked variant access and
centralizes affected formatting instantiations in
[one module](../native/src/format.cppm). Test such a correction on the actual
compiler, then verify Debug, Release and relevant consumers. These are scoped
interop decisions, not universal replacements for ordinary standard-library APIs.
Keep modules enabled and preserve duplicate-definition diagnostics.

## Isolate compiled module loading errors

If GCC reports `failed to read compiled module cluster`, check the compiler,
module paths, flags and a fresh build directory first. With GCC 16.2 on Windows and Linux,
changing the order of two using declarations in the Release CLI's
`main.cpp` alone reproduced `Bad file data`. Qualifying the name still failed.
Compiling the same consumer with [`-fno-module-lazy`](https://gcc.gnu.org/onlinedocs/gcc/C_002b_002b-Dialect-Options.html#index-fno-module-lazy)
loaded its interfaces eagerly and passed. That option is local to the
toolkit executable. Reproduce the problem before applying it elsewhere.

A successful contracts compile can still fail while linking
`handle_contract_violation`. The tested MSYS2 GCC 16.2 MinGW package failed
this recipe. A separate GCC 16.2 UCRT installation passed. Use `compare` on
the actual installations, keep the diagnostic and select a working profile
when the project requires contracts.

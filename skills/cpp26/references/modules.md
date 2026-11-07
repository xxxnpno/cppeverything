# Module and build decisions

A primary interface begins with `export module product.domain;`. Export only the
API. Put nontrivial implementations in a unit beginning `module product.domain;`.
Use `import std;` in each translation unit that needs the standard library. An
ordinary import is not a transitive export to all consumers. Keep the import graph
acyclic; break cycles by extracting shared types or changing dependency direction.

For a minimal CMake example, read `../assets/starter/CMakeLists.txt` (from the
skill root this is `assets/starter/CMakeLists.txt`). It registers interfaces in a
public `CXX_MODULES` file set, keeps implementation sources private, and links
consumers to the owning library. CMake scans the dependency graph; do not hardcode
the order of compilation or use a recursive glob instead of an explicit file set.

The CMake import-std gate is set before `project()` discovers CXX. Its identifier
comes from the exact CMake release's `Help/dev/experimental.rst`. Updating CMake
requires checking that source and rebuilding the sample. Never copy a guessed UUID
or silently fall back to includes. The starter intentionally fails on an unknown
CMake minor release until its recipe is verified.

Header units (`import <vector>;`) and named modules (`import std;`) are distinct.
The shipped CMake profile uses named modules; it does not support header units.
GCC also requires modular compilation to be enabled; the CMake generator supplies
the compiler's module flags. Use Ninja 1.11+ for dependency scanning.

Modules improve dependency isolation and can reduce repeated parsing. They do not
automatically improve runtime speed or make C++ memory safe. Large import graphs
can still limit parallel builds. Measure clean and incremental builds separately.

## Integration boundaries

C libraries, OS SDKs and macro-oriented dependencies can need textual headers.
Keep that code under a dedicated wrapper directory and expose C++ values/RAII
through a module. Record only the necessary paths in `policy.allow_preprocessor`.
The linter reports those boundary files; the exception is visible, not inferred.
If the project absolutely requires no application preprocessing, choose a dependency
with a usable module API or report the incompatibility.

GCC documents incomplete module support, including private module fragments and
some visibility/merging cases. Use an implementation unit instead of relying on a
private fragment. Compiler bugs need a minimal reproducer and exact version/flags.
Language servers can have different module/BMI compatibility than the compiler;
a build passing does not establish that editor navigation works.

Sources: [GCC modules](https://gcc.gnu.org/onlinedocs/gcc/C_002b_002b-Modules.html),
[CMake modules](https://cmake.org/cmake/help/latest/manual/cmake-cxxmodules.7.html),
[CMake 4.4.4 experimental features](https://github.com/Kitware/CMake/blob/v4.4.4/Help/dev/experimental.rst).

# Toolchain selection

The goal is maximum useful implemented C++, rather than compatibility with old
compilers. Compare recent releases and development builds on the same target and
required workload. A larger version number is not proof of greater usable support.

## Current research snapshot: 2026-11-07

- [GCC releases](https://gcc.gnu.org/releases.html): the newest released series is
  GCC 16; GCC 16.2 is available. Prefer the newest maintenance release.
- [GCC 17 changes](https://gcc.gnu.org/gcc-17/changes.html): development series,
  not a released compiler. Use a recorded source revision when testing trunk.
- [GCC C++ status](https://gcc.gnu.org/projects/cxx-status.html) and
  [libstdc++ status](https://gcc.gnu.org/onlinedocs/libstdc++/manual/status.html)
  distinguish language and library implementation. Refresh these before extending
  a feature recipe; do not treat this dated snapshot as a permanent latest version.

The starter's minimum is GCC 16.1, because it uses GCC's modern module path. It has
no maximum GCC version. The bundled CMake recipe verifies 4.4.x specifically:
the import-std API is experimental and its gate is version-dependent. This is a
build-recipe boundary, not a reason to avoid a newer compiler.

## Use the reports correctly

`doctor` checks import std, a two-translation-unit named module, expected, print,
inplace_vector, pack indexing, reflection, contracts, execution senders and trivial
unions. Each feature means **this exact sample compiled, linked and executed**.
It does not mean the entire proposal or standard is implemented. Failed optional
features are visible and do not fail the default profile. `--require <feature>`
makes a missing feature fatal; repeat for several requirements.

Reflection uses `-freflection`; contracts use `-fcontracts`. Probe flags get separate
CMI caches. Project verification applies required feature flags consistently and
saves `build/<configuration>/capabilities.json`. Installed libstdc++ may require
`-lstdc++exp` for print or contracts; the tool checks whether that archive exists.
Do not copy CMIs between compiler builds, flags, targets, standard libraries or
sanitizer profiles.

The probes use argument arrays without a shell and temporary directories. They
execute the selected compiler and the binaries it generates, so use trusted
toolchains. The tool does not install or update a compiler on the host.

## Reproducible and moving checks

The repository CI tests a pinned GCC image and a moving `gcc:latest` image. An
optional trunk workflow builds official GCC source at a selected revision and
uploads both the revision and capability evidence. A moving image/branch discovers
new support; a pinned revision reproduces it. Neither result proves the absence
of compiler bugs. Re-run relevant product tests before adopting a toolchain.

To consider Clang or MSVC, consult their official implementation tables and test
the actual library/module combination. This release's executable adapter supports
GCC only; it does not pretend to compare other compilers using GCC-specific flags.

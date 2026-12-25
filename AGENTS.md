# Working on cppeverything

For native ABI/binding changes run tests/integration_native.py. Verify actual C
and Python consumers, all corpus ids, exported symbols and compiled mutation
controls. Keep C++ exceptions/standard-library layouts inside the C++ boundary.
Experimental C++ flags must not reach C sources. The Python sanitizer host uses
the selected GCC's libasan; report its per-host leak-checking scope accurately.

The product helps coding agents use the newest verified C++ features, initially
with GCC, named modules and no application preprocessor directives. All public
content is English. Preserve compiler honesty: a tested snippet is not a complete
standard implementation, a lexical checker is not memory-safety analysis, and a
feature count is not a runtime performance score.

The self-contained distribution is `skills/cpp26/`. Keep its scripts, references
and starter usable after copying that one directory into another repository.
The root `cppe.py` only forwards to the compiled C++26 CLI. Do not duplicate
guidance across agent adapters. Do not add startup hooks or global installation
side effects. Existing destinations must never be overwritten implicitly.

Before changes to module/toolchain behavior, read `skills/cpp26/SKILL.md` and its
relevant reference. Check real compiler diagnostics and the owning official docs.
Prefer modern capabilities rather than silently degrading to old syntax.
Follow the skill's trailing-return, `main` and integer-type conventions in all
C++ assets and generated probe sources. Keep those conventions in the skill so
installed copies guide new code as well as the reference examples.

Build `build/native/bin/cppe` as in README.md before invoking the launcher.
For CLI changes verify the repository itself with `cppe verify . --build-dir
build/self --build-type Release`, run CTest and tests/integration_self_hosting.py.
For assembly changes use tests/integration_assembly.py with `--sweep` and
`--build-copy`. Preserve the workload oracle, binding and mutation checks.

For tooling changes run `python -m unittest discover -s tests -v`. For C++/template
changes generate a fresh project with `cppe init`, run strict lint, then verify
Debug and Release. CI also checks Linux ASan/UBSan. If that layer cannot run locally,
say so and check CI. Changes to packaging must test the copied skill's entry point.
Keep fixtures/evidence free of credentials and machine-specific private paths.

For porting/execution changes preserve exact binary stdout/stderr and exit
semantics, independent expectations, bounded output and the distinction between
mismatch and invalid reference/setup. Run tests/integration_porting.py; its
ordering and partial-output C++ mutations must compile and be rejected. Linux
CI also checks all ledger cases under ASan/UBSan. Performance ratios require
passing/stable results and unchanged selected artifacts; shared CI is no speed gate.

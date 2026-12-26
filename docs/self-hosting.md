# Building cppeverything with its own tools

The CLI in `skills/cpp26/native` implements `features`, `doctor`,
`compare`, `init`, `install`, `lint`, `verify`, `port`, `eval` and `asm`.
It runs without Python. Agent manifests, skill instructions and examples
remain data files. The repository keeps the earlier Python implementation
from [0.5.0](https://github.com/xxxnpno/cppeverything/tree/4856f21d592b66b3da7c8dacfa649603298d98db)
under `tests/oracle` for differential tests. Test imports and recipe paths
point at the current assets. No Python implementation ships in the skill.

## Reproduce the bootstrap

Use a fresh build directory per compiler and configuration. CMake bootstraps
the first executable. That executable reads the repository's `cppe.toml`,
checks the source policy and compiler features, builds a second copy, and runs
its CTests. Then use that copy to inspect the linter or verify a fresh project.

```sh
cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --parallel 2
./build/native/bin/cppe verify . --build-dir build/self --build-type Release --timeout 900
./build/self/bin/cppe lint . --strict
./build/self/bin/cppe asm inspect ./build/self/bin/cppe --symbol 'cppe::word_byte@'
python tests/integration_self_hosting.py --cli build/self/bin/cppe
```

On Windows include `.exe` in the inspected filename. The
[tokenizer study](tokenizer-study.md) compares linked scanner code with
`asm inspect`, measures alternative vector capacities with `asm sweep`
and times the actual executables with `port bench`.
The CLI supplies the checks and measurements. The agent edits source and
reviews the result. There is no unattended source-rewriting hook.

## Verification scope

- C++ tests cover parsers, Unicode, file I/O, binary process boundaries,
  symbol parsing, code generation checks and paired measurements.
- `integration_self_hosting.py` compares source diagnostics, generated
  files and catalog results with the earlier implementation. It also checks
  operation without Python on PATH and non-overwriting installation.
- `integration_assembly.py --build-copy` builds a skill copied outside this
  checkout and tests real instruction extraction, a wrong-symbol control,
  a dropped tail and an incorrect timed result. `--sweep` adds source variants.
- Compiler, porting, native-library and evaluation suites run the actual CLI.
  Python independently regenerates expected values for the frozen fixtures.
  The Python reference application and binding tests deliberately invoke Python.
- The [contributing guide](../CONTRIBUTING.md) covers sanitizer and platform
  requirements. Build and execute only trusted code. The tests are finite.

## Design

Use mature JSON and TOML parsers with pinned release archive hashes. Keep their
headers inside a data module boundary rather than implementing reduced grammars.
Expose filesystem/configuration, process execution, compiler probes, scaffolding,
policy checks, port contracts and task grading as focused modules. Select OS
implementations in CMake instead of application preprocessor conditionals.

The current native dependencies are nlohmann/json 3.12.0, toml++ 3.4.0 and pugixml
1.16 (JUnit XML), each checksum-pinned. They remain inside the parser boundary.
The ordinary C++26 modules expose owned values rather than foreign parser types.

Compare deterministic results against the frozen implementation after normalizing
only documented volatile evidence (timestamps, temporary directories and timings).
Use independent fixtures for binary streams, exit codes, malformed input, Unicode,
timeouts, process descendants, output limits and broken ports. Matching the old
implementation alone cannot establish correctness. Retain the existing real
compiler, port, native-binding and grader mutation controls.

## README research

Inspected on 2026-11-08: [uv](https://github.com/astral-sh/uv),
[Bun](https://github.com/oven-sh/bun), and
[llama.cpp](https://github.com/ggml-org/llama.cpp). Useful presentation patterns:
a concise opening, a small navigation row, installation before reference detail,
short runnable examples and links to deeper documentation. The new README keeps
the project's C++/Rust motivation and publishes only measured support claims.

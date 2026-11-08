# Porting cppeverything to C++26

The starting point is commit `4856f21d592b66b3da7c8dacfa649603298d98db`
(v0.5.0). Its Python implementation is the independent migration oracle, not a
runtime dependency of the native executable.

## Required end state

- Every public CLI command runs natively: features, doctor, compare, init,
  install, lint, verify, port example/check/bench and eval list/prepare/grade.
- The implementation uses named C++26 modules and `import std`. OS APIs and
  header-based parser libraries live behind explicitly listed boundaries.
- Preserve configuration, JSON report schemas, status/exit distinctions,
  exact binary process I/O, bounded execution, profile isolation, non-overwriting
  generation/installation, artifact checks and independent grader ownership.
- A copied `skills/cpp26` directory can build and run its own tools without a
  sibling repository. No Python process implements native CLI commands.
- Windows and Linux build/test the real executable; Linux also runs ASan/UBSan.
  Python remains useful for independent differential tests, example originals
  and Python library consumers.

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

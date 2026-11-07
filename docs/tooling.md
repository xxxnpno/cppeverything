# Tooling and configuration

Run `python cppe.py --help` or `python cppe.py <command> --help`. Installed copies
use `<project>/.agents/skills/cpp26/scripts/cppe.py` (or `.claude/skills/...`).
Python 3.11+ is the only Python runtime requirement; no packages are imported
outside the standard library. CMake/Ninja and GCC are separate native tools.

## Codex and Claude packaging

Codex loads the portable `plugin.json` and the `.agents/plugins/marketplace.json`
catalog. Claude uses `.claude-plugin/plugin.json` and its marketplace. Both expose
the same `skills/cpp26/` implementation and conventions; neither requires a
separate copy of the guidance. The `install --agent codex` command is a skill-only
alternative to installing the whole plugin.

For a Codex CLI that supports plugin commands, add the repository marketplace
and then `codex plugin add cppeverything@cppeverything`. For local development,
`codex plugin marketplace add /absolute/path/to/cppeverything` selects the working
copy. `codex plugin list --marketplace cppeverything --available --json` checks
discovery. Discovery validates package loading; it is not a model-quality test or
proof that a running chat has invoked the skill. Follow the
[official packaging documentation](https://developers.openai.com/plugins/build/plugins)
for the installation surfaces available in your client.

## Capability evidence

```sh
python cppe.py doctor --cxx /path/to/g++ --require reflection --require contracts --output reports/compiler.json
```

The default required profile is named modules, expected and print; import std is
an unavoidable prerequisite. Optional results remain visible. Known optional
names are `expected`, `print`, `inplace_vector`, `pack_indexing`, `reflection`,
`contracts`, `execution` and `trivial_union`. Repeat `--require` to make any fatal.
One flag-specific std-module cache is used for each profile, inside a temporary
directory. `--timeout` bounds each individual process, not the total command.

Reports have `schema_version: 1`, a UTC timestamp, compiler identity, version,
target, link flags, required names and per-feature status/steps. Each step includes
the actual argument array, return code, duration and the last 16,000 characters of
diagnostics. Temporary paths are diagnostic context, not retained binaries. The
JSON may contain local paths; inspect it before sharing.

`compare` accepts at least two repeated `--cxx` values. It ranks candidates by
required-profile success, the number of successful samples, then numeric version.
A candidate failing a required capability cannot be recommended. Missing compiler
paths are recorded and do not prevent evaluating the other candidates. The result
is a capability recommendation for these samples, not a performance benchmark.

Exit codes: `0` means the requested check passed, `1` means a policy/profile/build
check failed, `2` means invocation/configuration/environment failure. `--json`
prints JSON for normal check results; invocation errors go to stderr. `--output`
saves reports for doctor, compare and lint.

## Policy configuration

Generated projects use `cppe.toml`:

```toml
[toolchain]
required_features = ["reflection", "contracts"]

[scan]
roots = ["src", "tests"]

[policy]
allow_preprocessor = []
```

Scan roots must exist within the selected project. Without configuration, lint
scans C++ source/header extensions recursively, excluding `.git`, `.venv`,
`__pycache__`, `gcm.cache`, `build`, `vendor` and `third_party` directories. No
source files is a failure, not an empty success. Paths resolving outside the
project are not scanned.

Explicit `allow_preprocessor` relative globs permit directives and project headers
only for those boundary files. Example: `src/platform/*`. The matched files are
reported. This is a policy exception, not proof that a C API is wrapped correctly.
All source roots must be configured to get complete coverage.

| Rule | Default severity | Meaning |
| --- | --- | --- |
| CPPE001 | error | Preprocessor directive outside an explicit boundary |
| CPPE002 | error | Project header outside an explicit boundary |
| CPPE003 | warning | using namespace std |
| CPPE004 | warning | Manual allocation/ownership keyword; review placement new and other legitimate uses |
| CPPE005 | warning | std::endl flushing |
| CPPE006 | warning | reinterpret_cast |
| CPPE007 | error | Header-unit import unsupported by this build profile |
| CPPE008 | error | Missing export module declaration in an interface file |

`lint --strict` and `verify` fail on warnings too. The scanner ignores normal
comments/string/character/raw literals and handles line splicing and the `%:`
directive spelling. It is a limited lexical checker, not a complete C++ lexer,
parser, static analyzer or malicious-code validation boundary. Compiler checks and
human/agent semantic review remain necessary.

## Build profiles

`verify` runs strict lint, doctor with configured requirements, CMake configure,
build and CTest. It writes evidence under `build/debug`, `build/release` or
`build/debug-sanitize`. Changed compiler/flag profiles require a fresh `--build-dir`.
Feature flags are applied consistently through CMake. For experiments changing a
compiler at the same path, use a fresh build directory as well; a version string
alone cannot identify every local rebuild.

The CMake gate is pinned to verified **4.4.x**. New CMake minor versions require
an updated, tested recipe. The compiler has no upper-version restriction. You can
install CMake separately in a virtual environment with `pip install cmake==4.4.4`;
this is optional setup, not a CLI dependency.

`init --require <feature>` copies the same recipe used by doctor into
`tests/features/`, registers it with CTest and adds the required flags to the
generated CMake presets. This checks the feature inside the CMake/module build
as well as through the standalone compiler probe. Modify those samples into your
own product tests as the project grows.

On MinGW, some packages require libstdc++exp for print. The tool/template detects
the archive through the selected GCC. `stderr` is often a macro and is not made
available by `import std`; the starter uses `std::cerr` for diagnostics. Windows
sanitizer mode fails clearly instead of pretending it is covered. Linux CI provides
the ASan/UBSan check. Clangd may not consume GCC BMIs; no editor-compatibility claim
follows from a successful GCC build.

## Testing GCC trunk

The `GCC trunk` workflow is opt-in (`workflow_dispatch`). It compiles official GCC
source, which can take tens of minutes and substantial memory. `master` discovers
new support. Supply an official `gcc-mirror/gcc` SHA to reproduce a specific build.
The workflow records the resolved revision in its artifacts; it does not alter
the user's host compiler or publish a container image.

Locally, with Docker:

```sh
docker build -f containers/Dockerfile.trunk --build-arg GCC_REF=master --build-arg BUILD_JOBS=2 -t cppe-trunk .
docker run --rm -it -v "${PWD}:/workspace" cppe-trunk
python cppe.py doctor --require reflection --require contracts --output reports/trunk.json
```

To run the last command, use the shell inside the container. A branch name is
mutable; preserve `/opt/gcc-trunk/REVISION` with the evidence. There is no claim
that trunk is universally better than a release. Choose based on required feature
results and the tests of the actual software being developed.

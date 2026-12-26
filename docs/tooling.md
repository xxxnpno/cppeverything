# Tooling and configuration

[Build the C++26 CLI](../README.md#native-tools) before running commands.
From a checkout, use `./build/native/bin/cppe --help` or append `--help`
to a command. On Windows the binary ends in `.exe`. The examples below use
the repository build. A [copied skill](../skills/cpp26/SKILL.md#build-the-toolkit)
contains the same sources and assets.

The CLI searches above its executable, then above the working directory for
a skill or a checkout. Pin a specific installation with `--skill-root PATH`
or `CPPE_SKILL_ROOT`. The optional `python cppe.py` launcher forwards to a
local build or an explicit `CPPE_CLI` path. Python 3.11+ is needed for the
test suite and examples that invoke Python. Use `--python EXE` to select
the interpreter for a manifest's `{python}` placeholder.

## Assembly and timing

Use `asm list` to locate a symbol, then `asm inspect` on an x86-64 ELF or
PE/COFF binary with GNU objdump. Compare a previous build with `--baseline`.
For an executable experiment, `asm example` creates a checked workload,
`asm bench` builds and compares both implementations and `asm sweep` runs
isolated profile or source variants. The [assembly guide](../skills/cpp26/references/assembly.md)
covers symbol selection, instruction checks, GCC diagnostics and llvm-mca.
See the [tokenizer study](tokenizer-study.md) to compare a kernel with the
complete command or the [assembly study](assembly-study.md) for a checked
sum with an overflow guard.

In a [sweep](../skills/cpp26/references/assembly.md#read-a-sweep), trial 0
uses the original source with the first profile. Choose `--profile release`
first to compare against your Release settings. Match each numbered build
in the terminal and HTML report to the same zero-based entry in the JSON
`trials` array. Use the trial number to distinguish files with the same name.
The default comparison uses four rounds and a 3% minimum time saving across
all samples and in every round. Within each call order, both the pooled
saving and the median round saving must meet the threshold. A sweep requires GNU
ld and, for static libraries, GNU ar. Use `--rounds 1` for exploration without
a recommendation. Omit `--min-gain` in that mode.

Use `--html NEW_FILE` on `asm inspect`, `asm bench`, `asm sweep`,
`port check` or `port bench` to create a self-contained offline report.
All commands that accept `--output` or `--html` require fresh, distinct
filenames. Use `--json` to pipe evidence to another process. Inspect reports
before sharing. Diagnostics can include local paths, and JSON can contain
command arguments and previews of captured data.

## Behavioral ports and measurements

Use `port example <empty-directory>` to generate the complete ledger case study.
Use `port check <manifest> --output <report>` to compare exact stdio/exit behavior
and `port bench <manifest> --runs 11 --warmup 2 --output <report>` for
correctness-gated paired process measurements. Both accept `--json` and an
explicit `--candidate <executable>` override. See the
[walkthrough](porting.md) and the self-contained
[manifest/execution reference](../skills/cpp26/references/porting.md).

This interface executes the declared commands and captures bounded binary output.
`port example <directory> --library` also generates a C++26 native library and
C/Python consumers. Its `port-native.json` checks the Python application through
the binding; CTest runs the full corpus in-process. See
[native-library walkthrough](native-library.md) for ABI, loader and sanitizer scope.
It compares finite CLI cases; use application tests for other effects. Reports
record failed/blocked cases as well as successful checks, and suppress ratios
when correctness, repeat stability or selected-artifact consistency fails.
The CLI checks input hashes before timing and again at the end. See
`median_paired_ratio` for the median of A/B within each pair. The older
`reference_over_candidate_median_ratio` is the ratio of separate medians.
Both are reported to keep older result readers working.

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

`features` is an offline search over source-backed recipes, not a compiler-status
table. For example `features "optional borrow" --source --json` returns the exact
sample, language level, proposal references, flags, caveat and primary URL.
The same assets feed probing, generated tests and installed skill copies.

```sh
./build/native/bin/cppe doctor --cxx /path/to/g++ --require reflection --require contracts --output reports/compiler.json
```

The default required profile covers named modules, expected and print.
It requires `import std`. A full `doctor` probes all 23 recipes in the catalog
and reports optional failures. Use `features` to list the current identifiers.
Repeat `--require` to make a feature fatal. `--required-only` restricts probing to
baseline/requested facilities. Required flags are combined so that sample profile
matches the flags project verification will use.
One flag-specific std-module cache is used for each profile, inside a temporary
directory. `--timeout` bounds each individual process, not the total command.

Reports have `schema_version: 1`, a UTC timestamp, compiler identity, version,
target, flags, scope, required names and per-feature status/steps. Recipes carry
their source URL and SHA-256. Selected driver/frontend/library artifacts are also
fingerprinted. This is evidence about those artifacts, not a hermetic fingerprint
of every linker, system header or runtime dependency.

Each step includes its actual argument array, return code and duration. Long
diagnostics retain the start/end of stdout and stderr within an approximately
16,000-character budget, so verbose output does not erase the first stderr cause.
Timeout reports retain output produced before the timeout. Temporary paths are
diagnostic context, not retained binaries. JSON may contain local paths; inspect
it before sharing.

`compare` accepts at least two repeated `--cxx` values. It ranks candidates by
required-profile success, the number of successful samples, then numeric version.
A candidate failing a required capability cannot be recommended. Missing compiler
paths are recorded and do not prevent evaluating the other candidates. The result
is a capability recommendation for these samples, not a performance benchmark.

Exit code `0` indicates success, `1` a failed check or no match, and `2` an
invocation, configuration or environment failure. `--json` prints JSON for
normal check results. Invocation errors go to stderr. Use `--output NEW_FILE`
to save the report from `features`, `doctor`, `compare`, `lint` or `verify`.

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
`__pycache__`, `gcm.cache`, `build`, `vendor` and `third_party` directories.
An empty scan fails. Overlapping roots count each lexical file path once.
Traversal skips directory symlinks and Windows junctions. A file symlink
can point to another file inside the project. Its name as seen in the tree
determines diagnostic paths and boundary patterns. The scanner skips external
file targets and rejects external scan roots or a redirected external
`cppe.toml`.

The scanner checks the open stream through the C++26
[`native_handle()` interface](https://eel.is/c++draft/ifstream.members).
Windows uses the [normalized final path](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-getfinalpathnamebyhandlew)
of the handle. Linux checks [the descriptor link](https://man7.org/linux/man-pages/man5/proc_pid_fd.5.html)
and falls back to canonical paths when that information is unavailable.
These checks assume a trusted local project. Builds still run the project's
CMake and test commands.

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
| CPPE009 | warning | Uninformative type-template parameter, such as T, Ts or C2 |
| CPPE010 | warning | Leading int main syntax instead of the trailing-return convention |
| CPPE011 | warning | return std::move(name), requiring an elision/ownership review |
| CPPE012 | warning | NULL rather than nullptr |
| CPPE013 | warning | enable_if in an interface where an appropriate concept may express intent |

`lint --strict` and `verify` fail on warnings too. The scanner ignores normal
comments/string/character/raw literals and handles line splicing and the `%:`
directive spelling. It is a limited lexical checker, not a complete C++ lexer,
parser, static analyzer or malicious-code validation boundary. Compiler checks and
human/agent semantic review remain necessary.
The template-name rule recognizes explicit typename/class parameters; it does
not understand every constrained or nested declaration. The allocation rule
distinguishes a delete-expression from a deleted function. Forced-move warnings
are review prompts, not automatic rewrite orders.

## Build profiles

`verify` runs strict lint, required-profile probes, CMake configure, build and CTest.
It writes evidence under `build/debug`, `build/release` or `build/debug-sanitize`.
`--json` returns a single machine-readable result; `--output` saves another copy.
`verification.json` records passed/failed/skipped stages and all executed process
steps. `ctest.xml` is the CTest JUnit artifact. Failed stages never turn later
skipped checks into passes. The CLI tracks its build reports by digest and
refuses to overwrite unrecognized outputs. Use a fresh `--build-dir` if a
previous release left untracked CTest output in the directory.

Persistent builds record an incomplete verification before compiling and
track pending report changes for recovery. On Windows, a reader can briefly
[block a rename](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilew).
The CLI rechecks both files between attempts, with up to 2.63 seconds of
retry delays. Persistent conflicts stop publication. The diagnostic includes
the operation, attempt count, accumulated delay and system error code.

Sweep trials and graders run in new private build directories. They write each
compiler and test record once and save the complete verification at the end.
The returned JSON retains the verification evidence after cleanup.

Changed compiler/flag/fingerprinted-artifact profiles require a fresh `--build-dir`.
Feature flags are applied consistently through CMake. For experiments changing
other parts of a toolchain at the same path, use a fresh build directory as well;
this is not a complete environment snapshot. No stale probe cache is used.

The CMake gate is pinned to verified **4.4.x**. New CMake minor versions require
an updated, tested recipe. The compiler has no upper-version restriction. You can
install CMake separately in a virtual environment with `pip install cmake==4.4.4`;
this is optional setup, not a CLI dependency.

The default starter requires `checked_add` to preserve signed overflow semantics.
`init --require <feature>` copies the same recipe used by doctor into
`tests/features/`, registers it with CTest and adds the required flags to the
generated CMake presets. This checks the feature inside the CMake/module build
as well as through the standalone compiler probe. Modify those samples into your
own product tests as the project grows.
Contracts get an additional target with evaluation ignored, which must still
reject invalid external input. `init --agent codex` or `claude` also installs the
shared skill locally in the otherwise-empty new project.

## Independent artifact evaluation

`eval prepare <task> <empty-directory> [--agent codex|claude]` creates an unfinished
task. Both arms receive the same TASK.md. The no-agent arm receives no bundled
skill guidance in AGENTS.md; the optional agent arm installs the complete skill.
Clean global agent configurations are still necessary for a fair model comparison.
A prepared-workspace flag is not proof of model triggering.

`eval grade <task> <candidate> --json --output <report>` uses a fresh owned scaffold,
the supplied interface, candidate implementation sources and grader-owned tests.
Candidate CMake, tests and cppe.toml are ignored. An unavailable required toolchain
is `blocked` (exit 2), rather than a passing artifact. Functional/profile failure
returns 1; success returns 0. Reports include source hashes and nested verification
evidence. Temporary grader files are removed after the result.

`ranked_selection` uses 80 frozen Python-generated cases for a borrowed C++26 callback /
optional-reference API. `eval grade --sanitize` selects the supported Linux GCC
profile; unsupported Windows requests are blocked. Candidate source/interface
errors remain failed, while detected toolchain/owned-configure infrastructure
errors are blocked. Sources are copied and SHA-256 hashed as exact bytes; comments,
whitespace and an initial UTF-8 BOM may vary in the fixed interface. See
[artifact grading](../skills/cpp26/references/evaluation.md) for the precise scope.

The grader executes compiled candidate code. It is an independent behavioral
test harness, not a sandbox for untrusted code or a complete correctness proof.
See `evals/README.md` for paired-run methodology and the grader's own controls.

On MinGW, some packages require libstdc++exp for print. The tool/template detects
the archive through the selected GCC. `stderr` is often a macro and is not made
available by `import std`; the starter uses `std::cerr` for diagnostics. Windows
sanitizer mode fails clearly instead of pretending it is covered. Linux CI provides
the ASan/UBSan check. Clangd may not consume GCC BMIs; no editor-compatibility claim
follows from a successful GCC build.

## Testing GCC trunk

The [recorded compiler evidence](toolchain-evidence.md) includes the first passing
official-source GCC 17 run, its exact revision and the tested toolkit commit.

The `GCC trunk` workflow runs when its Dockerfile changes and accepts
manual `workflow_dispatch`. It compiles official GCC source, which can take tens
of minutes and substantial memory. `master` discovers
new support. Supply an official `gcc-mirror/gcc` SHA to reproduce a specific build.
The workflow records the resolved revision in its artifacts; it does not alter
the user's host compiler or publish a container image. Release/latest and trunk
share `tests/integration_compiler.py`: all discovered recipes are generated
together and checked in Debug, Release and Linux ASan/UBSan. Trunk also runs the
ledger differential/mutation controls. The source-build job has a 120-minute cap.

Locally, with Docker:

```sh
docker build -f containers/Dockerfile.trunk --build-arg GCC_REF=master --build-arg BUILD_JOBS=2 -t cppe-trunk .
docker run --rm -it -v "${PWD}:/workspace" cppe-trunk
cmake -S . -B build/trunk -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/trunk --parallel 2
./build/trunk/bin/cppe doctor --require reflection --require contracts --output reports/trunk.json
```

Run the final three commands inside the container. A branch name is
mutable; preserve `/opt/gcc-trunk/REVISION` with the evidence. There is no claim
that trunk is universally better than a release. Choose based on required feature
results and the tests of the actual software being developed.

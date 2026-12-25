# Related work and positioning

Research date: **2026-11-07**. These are adjacent projects found in GitHub searches
for C++26 agent skills, modern C++ AI guidance and module tooling. This is a
focused comparison, not an exhaustive claim about all repositories. Descriptions
below reflect the inspected READMEs, not an independent benchmark of each tool.

| Project | What it contributes | Design decision here |
| --- | --- | --- |
| [parasxos/cpp26-adapter](https://github.com/parasxos/cpp26-adapter) | Claude plugin and MCP reference tools; C++26 idioms including reflection and contracts; proposes standard forms even with incomplete local support | Keep the ambition for newer idioms, and gate delivered code on compile/link/run evidence from the selected GCC configuration |
| [thecompez/ai-for-modern-cpp](https://github.com/thecompez/ai-for-modern-cpp) | Agent rules, engineering guides, module reference code and evaluation scenarios; explicitly avoids experimental import std | Use import std deliberately and verify its compiler/library/build integration; keep this toolkit independent of a UI framework |
| [mohitmishra786/low-level-dev-skills](https://github.com/mohitmishra786/low-level-dev-skills) | Broad agent skills for compilers, debuggers, build systems and systems programming | Provide one focused, self-contained C++26 workflow with executable toolchain selection |
| [isocpp/CppCoreGuidelines](https://github.com/isocpp/CppCoreGuidelines) | Established engineering guidance on ownership, interfaces and resource management | Preserve lifetime and ownership reasoning; new syntax cannot substitute for correctness |
| [cpp-best-practices/cmake_template](https://github.com/cpp-best-practices/cmake_template) | General CMake project setup and engineering tooling | Supply a narrower module/import-std starter rather than a large general-purpose dependency stack |

These projects deserve credit for the existing work. No source code, skill body
or knowledge corpus was copied from them. Repository content was written for this
project using official specifications/manuals and local compilation experiments.
Links are references, not endorsements or performance comparisons.

## Second pass: plugin and evaluation engineering

The second inspection looked at the actual skill/catalog/evaluation sources, not
just repository popularity. [research-snapshot.json](research-snapshot.json)
records inspected paths, blob identities and the decisions drawn from them.

| Source inspected | Useful pattern | Implemented here |
| --- | --- | --- |
| [Trail of Bits modern-cpp](https://github.com/trailofbits/skills/tree/main/plugins/modern-cpp/skills/modern-cpp) | Task routing and concrete modernization examples | Focused workflow/diagnostic references and searchable recipes with precise caveats |
| [Superpowers](https://github.com/obra/superpowers) | Composable workflows across several agent hosts | Create/review/verify entry points sharing one policy; task-specific reading without mandatory approvals, hooks or delegation |
| [Addy Osmani's skill evals](https://github.com/addyosmani/agent-skills/tree/main/evals) | Distinguish structural, routing and behavioral evidence | Artifact grading and explicit limits on what package/probe checks establish |
| [Anthropic skill-creator schemas](https://github.com/anthropics/skills/blob/main/skills/skill-creator/references/schemas.md) | Portable prompt/expected-output/expectation records | Bundled evaluation prompts plus separately prepared task workspaces |
| [OpenAI skill-creator](https://github.com/openai/skills/tree/main/skills/.system/skill-creator) | Focused entry points, bundled resources and host UI metadata | Shared self-contained skill, progressive references and agents/openai.yaml |

The C++ comparisons informed a specific choice: generation should stay ambitious
about current facilities while implementation claims come from the exact compiler
and library configuration. A large paper index or a modernization table cannot
establish that an application links or that a runtime property holds.

Version 0.2's resulting changes are executable: 19 recipe entries feed discovery/probes and
generated CTests; the verifier records stage outcomes and tests combined flags;
two task graders own their build/test harnesses. Positive solutions and known-bad
controls test the graders. These controls do not measure model improvement or
prove that a host routed a real request to the skill.

The next research pass extends this into behavioral porting and paired process
measurement. It inspects parser compatibility/validation and benchmark practice
in Ada, fast_float, simdjson and Google Benchmark. The ledger case study and
mutation controls exercise those decisions; see [porting](porting.md) and
[source identities](porting-research.json). The current catalog has 23 recipes,
including borrowed callbacks, checked span access and in-place cancellation.

## Assembly experiments in 0.6

- [Compiler Explorer's assembly parser](https://github.com/compiler-explorer/asm-parser/tree/0a4f67444c0ec848135bd021c10767f834c31e5d)
  informed the decision to preserve binary instruction bytes and account
  for terminal padding explicitly.
- [cargo-show-asm](https://github.com/pacak/cargo-show-asm/tree/5c0b140c004b1a90cd839745cedced6549995eea)
  informed function selection and optional LLVM analysis. Here the user
  chooses a specific back edge and reviews the modeled path.
- [Google Benchmark](https://github.com/google/benchmark/blob/44fe2bc08fd94dc07c531b8aa8c839e49f1314fc/docs/user_guide.md#preventing-optimization)
  motivated reviewing emitted calls and keeping measured work observable.
  The example stores and validates every result, alternates order and
  keeps batch observations.
- [GCC 16.2's checked integer implementation](https://github.com/gcc-mirror/gcc/blob/releases/gcc-16.2.0/libstdc%2B%2B-v3/include/c_compatibility/stdckdint.h#L67-L73)
  suggested trying the C++26 checked facility for prefix overflow. The
  [assembly study](assembly-study.md) checks both target code and behavior.

These are design references. The implementation and fixtures are local.

## What the request means technically

The problem is a mismatch between familiar generated C++ patterns and the features
of a current compiler. A useful response combines task-specific context with a
build-feedback loop. Instructions alone cannot determine whether a shipped
compiler package has matching standard-library modules, link libraries or an
implemented proposal.

The chosen artifact is a portable Agent Skill, Codex/Claude plugin wrappers and a
local CLI. It can be used without running an MCP server or downloading a model. The
Python code orchestrates compilers and files; product example code remains C++26.
This does not retrain model weights or guarantee that an agent follows guidance.

The user clarified that the priority is the newest compiler with the most usable
features. Therefore the tool accepts current and trunk GCC paths, measures
capabilities and ranks candidates; it does not freeze the project on its minimum
compiler. Cross-vendor comparison needs real adapters and is not claimed in v0.1.

## Primary sources used

- [GCC releases](https://gcc.gnu.org/releases.html) and
  [GCC 17 changes](https://gcc.gnu.org/gcc-17/changes.html): released vs development versions.
- [GCC C++ status](https://gcc.gnu.org/projects/cxx-status.html): individual language features.
- [GCC modules](https://gcc.gnu.org/onlinedocs/gcc/C_002b_002b-Modules.html): module compilation and limitations.
- [GCC C++ options](https://gcc.gnu.org/onlinedocs/gcc/C_002b_002b-Dialect-Options.html): reflection/contracts flags.
- [libstdc++ using](https://gcc.gnu.org/onlinedocs/libstdc++/manual/using.html): additional linkage requirements.
- [CMake module support](https://cmake.org/cmake/help/latest/manual/cmake-cxxmodules.7.html)
  and [4.4.4 experimental gate](https://github.com/Kitware/CMake/blob/v4.4.4/Help/dev/experimental.rst).
- [Agent Skills specification](https://agentskills.io/specification) and
  [Claude plugin manifests](https://code.claude.com/docs/en/plugins-reference).

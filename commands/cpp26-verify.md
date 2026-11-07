---
description: Verify a C++26 project and diagnose the first causal failure from structured evidence.
argument-hint: <project directory and compiler/profile>
---

Use `${CLAUDE_PLUGIN_ROOT}/skills/cpp26/SKILL.md` and its diagnose/verify workflow.
Verification scope: $ARGUMENTS

Run the bundled verifier for the requested compiler/profile and inspect its
`verification.json`. Report failed/skipped stages and exact evidence. Use
`references/diagnostics.md` when needed. A successful syntax check or lexical scan
does not establish that the project links, runs or is memory-safe.

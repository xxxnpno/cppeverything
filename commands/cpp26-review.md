---
description: Review C++26 code for real bugs, module/toolchain consistency and project conventions.
argument-hint: <files or change to review>
---

Use the shared cpp26 skill at `${CLAUDE_PLUGIN_ROOT}/skills/cpp26/SKILL.md`.
Follow its review workflow in `references/workflows.md`; read only the relevant
language/build guides. Review this scope: $ARGUMENTS

Report concrete triggers and file locations. Distinguish bugs, profile violations
and optional improvements. Use lexical checks as a first pass, then inspect
lifetimes, errors and module build evidence. Do not modify code when only a review
was requested, and do not claim checks that were not run.

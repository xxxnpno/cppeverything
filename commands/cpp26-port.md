---
description: Port a program or component to current C++ while preserving its behavioral contract and measuring the actual workload.
argument-hint: "[program or component and desired boundary]"
---

Use the shared skill at `${CLAUDE_PLUGIN_ROOT}/skills/cpp26/SKILL.md` and its
`references/porting.md` guide for this request:

$ARGUMENTS

Inspect the original implementation/callers and establish observable semantics,
ownership and representative workloads. Select verified current GCC features and
implement the requested C++ boundary. Use differential process checks when stdio
and exit status cover the interface; add caller-level checks for other effects.
Measure a Release workload after correctness. Report actual evidence and its scope.

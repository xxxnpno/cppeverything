# Grade a public C++ artifact task

Use this for the toolkit's fixed development tasks. For a product port, use
[porting.md](porting.md) and caller-level tests for its own contract. These graders
make no model calls and do not establish skill loading, explanation truthfulness,
model improvement or general program equivalence.

```sh
cppe eval list
cppe eval prepare ranked_selection <empty-directory>
cppe eval grade ranked_selection <candidate-directory> --json --output result.json
cppe eval grade ranked_selection <candidate-directory> --build-type Debug
```

`prepare --agent codex|claude|portable` installs this skill locally for an explicitly
labeled skill-on arm. It does not prove the agent used it. Keep comparison arms
and their environments separate.

## Contracts and evidence

| Task | Exercised behavior |
| --- | --- |
| `checked_total` | Strict integer parsing, first-prefix overflow and 45 Python-generated big-integer cases |
| `bounded_queue` | Inplace-vector FIFO, typed errors, edge values and an independent sequence model |
| `ranked_selection` | Borrowed function_ref, optional const reference, non-copyable records, stable ties, int64 ranks and observable callback semantics |

Ranked selection invokes rank once per record in input order, returns the original
first greatest record and propagates callback exceptions. Empty/all-negative,
full-width and precision-boundary rankings are covered. The Python max-index
oracle supplies 80 fixed and seeded cases. C++ tests check alias identity,
mutation and exceptions. Both oracle datasets are frozen in the skill
for native grading. The repository test suite independently regenerates them. The prepared smoke test is smaller than the grader's suite.

The grader creates a fresh owned scaffold. Only the supplied interface/body are
copied; candidate CMake, tests, main and config are ignored. Interface tokens are
fixed; whitespace/comments and an initial UTF-8 BOM may vary. Sources are hashed
and copied as exact bytes, including line endings. Missing/non-UTF-8 source or a
changed interface is a failure.

Reports retain hashes, build/profile, compiler/probe evidence, CTest outcomes and
applicable oracle observations. Review source/transcripts for properties beyond
finite tests, such as general lifetime, complexity and workflow compliance.

## Sanitizers and statuses

`eval grade --sanitize` requests the supported Linux GCC ASan/UBSan profile in
addition to normal Debug/Release checks. Windows requests are blocked. Exit 0 /
`passed` means the fixed checks passed. Exit 1 / `failed` means candidate
input/interface/policy/build/behavior failed. Exit 2 / `blocked` means detected
compiler/profile or grader infrastructure unavailability. Candidate compile/test
failures remain failed; failure configuring the owned harness is infrastructure.
Invalid invocation paths/options print setup diagnostics. Preserve blocked counts.

## Public development scope

These tasks/graders are public. The ranked-selection solution fixture is outside
the installed skill, in repository tooling controls; publication still prevents
calling this a secret held-out benchmark. Use separate tasks for generalization
claims. Compiled mutants test the checker, not an AI model's capability.

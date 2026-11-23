# M10a round-2 findings and fixes

Source review: `reports/m10/REVIEW_CODE_ROUND_2.md` (NEEDS_CHANGES, 1 CRITICAL / 1 MAJOR / 2 MINOR).

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| F1 | CRITICAL | iv-simplify folded comparisons in the loop header, which runs once more with `iv == upper + step`, so the exit-path value was replaced by a constant (silent miscompile) | The pass now skips the header block entirely (`index == induction.header`), keeping the guard exclusion: the proven range only holds in body blocks entered through the guard (`src/ssa/opt.cpp`, ivSimplify) | `testIvKeepsHeaderComparison` (header comparison survives, exit still returns it); `testIvSimplifiesBoundedComparison` still pins the body fold; mutant `no-iv-header-guard` red |
| F2 | MAJOR | Inlining a callee with no `Return` left `call.dest` undefined and the post-`inline` verify threw | `inlineOneCall` bails out before rewriting when `call.dest != kNoValue && returns.empty()`; the call stays in place (`src/ssa/opt.cpp`) | `testInlineUnreachableCallee` (may-trap self-loop callee, two call sites) optimizes and verifies |
| F3 | MINOR | iv-simplify contract claimed constant comparisons and "no comparison outside the guard-proven range", contradicting the code | Contract text rewritten: body blocks only, header and guard excluded, constant compares belong to constant-fold; `M10_IMPLEMENTATION.md` row aligned | `contract()` text; `testContractsDeclared` unchanged |
| F4 | MINOR | The Branch arm of the split-target retarget was unpinned; the fixture only used `jump`-terminated call blocks | Added `testInlineRetargetsSuccessorPhiBranch` (call blocks end with a `branch` on a parameter into `{join, extra}`) and mutant `no-branch-phi-retarget`, which drops both branch targets | mutant red (the fixture uses a runtime condition, so constant folding cannot turn the branch into a jump) |

Verification: `langc_ssa_opt_tests` green; `reports/m10/mutations.sh` 13 mutants, 0 failures;
`reports/m10/opt_differential.sh` equal statuses at O0/O1/O2; full gate in `reports/m10/checks.tsv`.

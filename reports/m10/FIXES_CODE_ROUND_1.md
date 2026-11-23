# M10a round-1 findings and fixes

Source review: `reports/m10/REVIEW_CODE_ROUND_1.md` (NEEDS_CHANGES, 1 CRITICAL / 1 MAJOR / 3 MINOR).

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| F1 | CRITICAL | Inlining split the caller block but left successor phis pointing at the split block (`SSA phi has non-predecessor` after `inline`) | When the tail is split off, every successor phi incoming fed by the split block is retargeted to the continuation block (`src/ssa/opt.cpp`, inlineOneCall) | `testInlineRetargetsSuccessorPhi`; source-level `reports/m10/workloads/inline_phi.lang` builds and exits 2 at O0/O1/O2; mutant `no-inline-phi-retarget` red |
| F2 | MAJOR | ADCE collapsed a branch into a join that carries phis, invalidating those incoming pairs | ADCE skips when the join block has phis (`src/ssa/opt.cpp`, adce) | `testAdceSkipsJoinWithPhi` verifies after optimize; mutant `no-adce-join-phi-guard` red |
| F3 | MINOR | iv-simplify's constant-comparison branch used `checkedBinary`, which never handles comparisons — dead code plus an overstated contract | Removed the branch (constant folding owns constant compares) and corrected the contract/implementation tables | `M10_IMPLEMENTATION.md` iv row; fold tests unchanged |
| F4 | MINOR | No test or mutant covered a non-tail call whose successor has a phi, so F1 shipped | Added `testInlineRetargetsSuccessorPhi` (two call sites, join phi) and the two mutants above | mutation harness: 11 mutants, all red |
| F5 | MINOR | "O1 output unchanged" was size-evidenced only | Claim narrowed in `M10_IMPLEMENTATION.md` to size-level (all 15 M9 workloads reproduce their baseline O1 IR sizes; bytes are not golden-pinned) | `reports/m10/opt_vs_baseline.tsv` vs `baseline_476198c.tsv` |

Verification after the fixes: `langc_ssa_opt_tests` green, `reports/m10/mutations.sh` 0 failures
(11 mutants red), `reports/m10/opt_differential.sh` equal statuses for all workloads including the
new `inline_phi.lang`, full gate in `reports/m10/checks.tsv`.

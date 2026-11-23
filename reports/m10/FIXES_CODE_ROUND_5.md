# M10a round-5 findings and fixes

Source review: `reports/m10/REVIEW_CODE_ROUND_5.md` (NEEDS_CHANGES, 1 CRITICAL / 1 MAJOR / 3 MINOR).

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| R5-C1 | CRITICAL | Duplicate function names resolved inconsistently — `ssa::verify` takes the first definition, the inline index the last — so a name-matched splice could inline a different body and change the result (probe: O1 returns 4, O2 returns 6) | `inlineFunctions` declines inlining when `index.size() != program.functions.size()` (`src/ssa/opt.cpp`), with the reason in a comment | `testInlineSkipsDuplicateNames`; mutant `no-duplicate-name-guard` red |
| R5-M1 | MAJOR | Inlining a callee whose entry block has phis produced `SSA phi predecessor count mismatch` (the split edge has no incoming value) | `inlineOneCall` returns early for callees with entry phis | `testInlineSkipsEntryPhi`; mutant `no-inline-entry-phi-guard` red |
| R5-m1 | MINOR | `loop-canonicalize` postcondition claimed every natural loop gets a unique outside predecessor while the pass skips loops with zero or multiple outside predecessors | Postcondition now states the skip; the pass text already described the single-predecessor rule | `testLoopWithMultipleOutsideSkipped` (two outside predecessors preserved); contract gate row |
| R5-m2 | MINOR | SCCP contract/doc said a constant branch marks only its taken arm, which is false for a condition that becomes constant after the first scan | Contract and `M10_IMPLEMENTATION.md` now say "already constant when first scanned"; later refinement keeps both arms marked (sound, less precise) | contract text; `testSccpFoldsEqualArmPhi`/`testSccpUsesExecutableEdges` still green |
| R5-m3 | MINOR | A refused inline left freshly appended callee values in the caller value table | Both refusal paths after remap allocation now `caller.values.resize(original_values)` | `testSingleSiteNonTailNotInlined` asserts the value count is unchanged; mutant `no-refusal-value-rollback` red |

Verification: `langc_ssa_opt_tests` green; `reports/m10/mutations.sh` 20 mutants, 0 failures;
`reports/m10/opt_differential.sh` equal statuses at O0/O1/O2; full gate in `reports/m10/checks.tsv`.

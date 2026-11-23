# M10a round-7 finding and fix

Source review: `reports/m10/REVIEW_CODE_ROUND_7.md` (NEEDS_CHANGES, 0 CRITICAL / 0 MAJOR / 1 MINOR).
The reviewer independently re-verified the frozen diff hash, scope, `checks.tsv` (95 PASS / 0 FAIL),
measurement sentences and two spot checks.

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| M7-1 | MINOR | "trap exit statuses 132 and 251 preserved" mislabels 251: 132 is SIGILL, while 251 is the ordinary `-5` return of `neg_expr`/`neg_literal`/`neg_local` (`tests/m4/end_to_end_test.sh:133` asserts that status without a trap) | The sentence now names both groups: trap status 132 for `divzero`, `overflow`, `unary_min_trap`, `dead_overflow`, `dead_trap`, `double_neg`, and the normal `-5` return 251 for the three negation workloads; `FIXES_CODE_ROUND_6.md` M6-2 corrected the same way | `reports/m10/opt_vs_baseline.tsv` status columns; workload sources under `tests/m4/corpus/` and `reports/m9/workloads/`; `reports/m10/logs/opt-o2-differential.log` |

Verification: documentation-only change; `reports/m10/mutations.sh` (20 mutants) and the full gate
were re-run, `reports/m10/checks.tsv` 95 PASS / 0 FAIL.

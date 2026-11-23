# M10a round-8 finding and fix

Source review: `reports/m10/REVIEW_CODE_ROUND_8.md` (NEEDS_CHANGES, 0 CRITICAL / 0 MAJOR / 1 MINOR).
The reviewer rebuilt and ran all 16 workloads from the frozen tree and confirmed the status
classification and every measurement sentence; it found one incomplete evidence pointer.

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| M8-1 | MINOR | The M7-1 evidence cell cited only `tests/m4/corpus/`, which does not contain `double_neg`, `dead_overflow` or `dead_trap` (they live in `reports/m9/workloads/`) | The row now cites both directories; all nine workload sources it names resolve | `reports/m10/opt_differential.sh` iterates `tests/m4/corpus/`, `reports/m9/workloads/` and `reports/m10/workloads/` |

Verification: documentation-only change; full gate re-run, `reports/m10/checks.tsv` 95 PASS / 0 FAIL,
`reports/m10/mutations.sh` 20 mutants red.

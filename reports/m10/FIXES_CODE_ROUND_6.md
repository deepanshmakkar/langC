# M10a round-6 findings and fixes

Source review: `reports/m10/REVIEW_CODE_ROUND_6.md` (NEEDS_CHANGES, 0 CRITICAL / 0 MAJOR / 2 MINOR; the reviewer independently re-ran the round-5 probes and found the code sound).

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| M6-1 | MINOR | "O1 and O2 produce identical executables" was not measured: the TSV records sizes only, and `cmp` shows different bytes for `double_neg`/`dup_expr` | Sentence rewritten: identical executable *sizes*, byte-identical on the 14 workloads with identical IR, same-size but different bytes on `double_neg`/`dup_expr`; O0 differs in size on the four stated workloads | `reports/m10/opt_vs_baseline.tsv` columns `exe_o0/exe_o1/exe_o2` |
| M6-2 | MINOR | "traps preserved: 132/251 statuses match" reads as a fraction no evidence supports | Rewritten to "all 16 workloads exit identically at O0/O1/O2"; round 7 then clarified that 132 is the trap status and 251 is the normal `-5` return | `reports/m10/opt_vs_baseline.tsv` status columns; `opt_differential.sh` output |

Also staged the worktree copy of `reports/m10/checks.tsv` (the index had held an earlier
`format-check FAIL` row from a mid-round gate run) so the committed gate record matches the reviewed
evidence.

Verification: full gate re-run after the edits — `reports/m10/checks.tsv` 95 PASS / 0 FAIL,
`reports/m10/test_counts.tsv` 9 configurations x 20 tests; `reports/m10/mutations.sh` 20 mutants red.

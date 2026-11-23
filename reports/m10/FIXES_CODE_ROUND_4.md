# M10a round-4 findings and fixes

Source review: `reports/m10/REVIEW_CODE_ROUND_4.md` (NEEDS_CHANGES, 1 CRITICAL / 1 MAJOR / 2 MINOR).

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| R4-C1 | CRITICAL | `strengthReduce` accepted a self-loop (`latch == header`); the accumulator add then ran on the guard-failing extra iteration, which the `init*K`, `upper*K`, `step*K`, `(upper+step)*K` proof never bounds — verifier-accepted IR that traps and returns a wrong value | `strengthReduce` now skips loops whose latch is the header, with the reason in a comment (`src/ssa/opt.cpp`) | `testStrengthReduceSkipsSelfLoopHeader` (mul `iv * 1000000000` over `[0,2]` with `iv < 2` guard keeps the multiply); mutant `sr-self-loop-header` red |
| R4-M1 | MAJOR | The measurements paragraph contradicted `opt_vs_baseline.tsv`: it claimed three growing workloads including `inline_phi` (now 842→842, inlining declines there after the round-3 rule), said executable sizes were identical, and mis-attributed the growth | Paragraph regenerated from the TSV: 14 of 16 match O1, two grow (`double_neg` 549→599, `dup_expr` 741→827); O1 and O2 produce identical executables while O0 differs on four workloads (16232 vs 15904); growth attributed to the tail splice with recorded dumps | `reports/m10/logs/{dup_expr,double_neg}-dump.log` (`after inline 8 -> 13`, `4 -> 5`); `reports/m10/opt_vs_baseline.tsv` |
| R4-m1 | MINOR | "13 of 16" instead of the recounted 14 of 16 (0 better, 14 equal, 2 worse) | Corrected to 14 of 16 | same TSV |
| R4-m2 | MINOR | `adce` postcondition said "results used outside" while the pass requires results *not* used outside | Contract text now reads "no effects, results not used outside the arms"; visible through `--dump-passes` | `contract()`; contract gate row unchanged |

Verification: `langc_ssa_opt_tests` green; `reports/m10/mutations.sh` 17 mutants, 0 failures;
`reports/m10/opt_differential.sh` equal statuses at O0/O1/O2; full gate in `reports/m10/checks.tsv`.

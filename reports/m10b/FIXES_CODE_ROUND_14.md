# M10b code review round 14 — fixes

Reviewer run `del_mwzvg2wm_6hbj`, fresh context, `opencode-go/deepseek-v4.1-flash`, thinking `max`:

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 3
FINDINGS: F1 reports/m10b/RESEARCH_RECORD.md:50, :156 + reports/m10b/CODE_REVIEW_REQUEST.md:55
          F2 reports/m10b/RESEARCH_RECORD.md:174
          F3 src/ssa/opt.cpp:2671-2672
```

It confirmed both round-13 fixes closed (all §2 diagnostics real: 20 of 21 literal, the 21st the
excepted template; V5/V6/V11 in the DSE section), the frozen diff hash `46d825e2…` matched the tree
under the gate's exclusion list, HEAD `578c1ae`, no `spec/`/`SCOPE.md` edits, 102/102 gate rows with
one log each, 9 configurations × 21 ctest tests, 46/46 mutants (re-killing `dse-call-barrier` and
`no-field-exact` in its own scratch build), 48/48 byte equality, O1 9 / O2 24 stages, no gate
weakening (93 shared gate rows, 11 changed by path rename or tightening).

| # | Severity | Finding | Fix |
| --- | --- | --- | --- |
| F1 | MINOR | Three citations of `testStoreIsObservableRoot`, renamed to `testStoreIsDceRoot` in round 6 | All three now say `testStoreIsDceRoot`; every backticked `test*` name in the four reports was checked to resolve to a definition in `tests/unit/` |
| F2 | MINOR | `RESEARCH_RECORD.md:174` claimed executable sizes unchanged for all 16 workloads, unsupported: `baseline_578c1ae.tsv` has 15 rows and its binaries drift with byte-identical IR, and O0 differs from O1 on four workloads | Replaced with the measured statement: O1 == O2 on all 16, O0 differs on `neg_expr`, `neg_literal`, `neg_local`, `fold_chain` (16232 → 15904 B), baseline column not comparable (drift, 15 rows) |
| F3 | MINOR | Comment at `src/ssa/opt.cpp:2671` called a store-only slot "an observable write", contradicting `RESEARCH_RECORD.md:151-152` | Reworded: the write has no observer under the no-escape substrate, but removing slot writes belongs to DCE, so promotion declines |

Reviewer's non-finding notes kept as-is deliberately: `RESEARCH_RECORD.md:193` "mutants 44/44"
is a dated round-10 record, and the `opt-contracts` row is a documentation-side grep (new row, not a
relaxation of an old one); both are recorded in the round-14 review above.

## Evidence after the fixes

- `cmake --build build/debug` rc 0; `build/debug/langc_ssa_opt_tests` rc 0.
- `reports/m10b/M10B.diff` regenerated; hash in `reports/m10b/M10B.diff.sha256`.
- Full gate `bash reports/m10b/run_checks.sh` rc 0, 102/102 PASS (`reports/m10b/checks.tsv`).

# M10b code review round 15 — fixes

Reviewer run `del_mwzwojir_ph89`, fresh context, `opencode-go/deepseek-v4.1-flash`, thinking `max`:

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 2
FINDINGS: M10b-R15-F1 reports/m10b/M10B_IMPLEMENTATION.md:75, :138
          M10b-R15-F2 reports/m10b/CODE_REVIEW_REQUEST.md:27
```

It confirmed round-14 F2 and F3 genuinely fixed (every asserted number in `RESEARCH_RECORD.md:173-178`
recomputed from the two tsv files; the only surviving "observable" in `src/` is the DCE-root spec
citation at `src/ssa/opt.cpp:140`), the frozen diff hash `d332e907…` matching the tree, HEAD
`578c1ae`, no `spec/`/`SCOPE.md` edits, 102/102 gate rows with 102 logs (no missing, extra or empty),
9 configurations × 21 ctest tests, 46 labels = 46 kills = 6 `disable_pass` + 17 `disable_check` + 23
`run_mutant`, 48/48 byte equality, 21 contracts and 32 test refs all defined and registered, O1 9 /
O2 24 stages, an independent clang/debug scratch build running three suites rc 0, and three mutants
re-applied by hand (rc 134 each) matching the log.

| # | Severity | Finding | Fix |
| --- | --- | --- | --- |
| F1 | MINOR | The alias row and the §7 limitations sentence said `NoAlias` only for distinct slots and `MayAlias` "otherwise", contradicting `src/ssa/opt.cpp:2320-2327`, the test at `tests/unit/ssa_opt_test.cpp:2804-2821` and `PROPOSAL.md` §5.1, which return `NoAlias` for disjoint ranges of one slot | Both now state the five proposal rows: different slots and disjoint ranges → `NoAlias`; partial overlap, width mismatch and anything unproven → `MayAlias`; identical range and width → `MustAlias`. `TRACEABILITY.md` gained the disjoint-range clause too |
| F2 | MINOR | The round-14 history sentence in `CODE_REVIEW_REQUEST.md` still backticked the removed test name, leaving one unresolvable `test*` token | Reworded to prose ("stale references to a test name renamed in round 6"); all 21 backticked `test*` tokens across the five reports now resolve to `void` definitions in `tests/unit/` |

## Evidence after the fixes

- `reports/m10b/M10B.diff` regenerated; hash in `reports/m10b/M10B.diff.sha256`.
- Full gate `bash reports/m10b/run_checks.sh` rc 0, 102/102 PASS (`reports/m10b/checks.tsv`).

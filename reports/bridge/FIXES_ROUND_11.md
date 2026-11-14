# Bridge fixes — round 11

Two round-11 findings fixed.

- **F11-1 MINOR** `constExprType` silently returned `Error` past depth 128, so
  very deep unselected const-`if` branches could hide unknown names, dead calls
  or arm mismatches with rc 0. It now emits exactly one `E0703 constant
  evaluation limit exceeded` and sets the existing `const_limit_hit_` flag,
  consistent with the documented CTFE depth limit. Shallow branches still report
  `E0301`/`E0201`/`E0305`; deep branches never silently accept.
- **F11-2 MINOR** `reports/bridge/run_checks.out` was stale (11:32, predating the
  final source/test edits). It is regenerated from the final 61-check gate that
  ran after all round-11 edits.

## Regressions

Bridge contract now has 105 checks, adding deep dead-branch cases:

- 130 nested unary negations around an unknown name: one `E0703`, no `E0201`;
- 140-term dead arm with mismatched type: one `E0703`, no `E0301`;
- 140-term dead call: one `E0703`, no `E0305`.

## Evidence

`reports/bridge/checks.tsv`: 61/61 PASS.
`reports/bridge/test_counts.tsv`: 9 configurations × 15/15.
`reports/bridge/run_checks.out`: regenerated, 0 failures.
Bridge contract: 105/105, 0 failures.

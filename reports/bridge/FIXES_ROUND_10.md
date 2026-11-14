# Bridge fixes — round 10

One round-10 finding fixed.

- **F10-1 MINOR (F9-1 regression)** `constExprType`'s unary case recursed into its
  integer operand, so a legal minimum literal in an unselected const-`if` branch
  (`else { -2147483648 }`, `-0x80000000`, `-2_147_483_648`,
  `-2147483648i32`) was rejected as out of range. The unary type check now
  mirrors `evalConst`'s signed-minimum special case for a directly negated
  decimal/hex/underscored/suffixed magnitude `2147483648`, returning `i32`
  without evaluating the branch. A positive `2147483648` in a dead branch is
  still rejected with one `E0305`.

## Regressions

Bridge contract now has 99 checks, adding for each of the four minimum
spellings in an unselected const-`if` branch: the program runs with the selected
value and empty stderr; `else { 2147483648 }` is still rejected with exactly one
`E0305`.

## Evidence

`reports/bridge/checks.tsv`: 61/61 PASS.
`reports/bridge/test_counts.tsv`: 9 configurations × 15/15.
`reports/bridge/run_checks.out`: 0 failures.
Bridge contract: 99/99, 0 failures.

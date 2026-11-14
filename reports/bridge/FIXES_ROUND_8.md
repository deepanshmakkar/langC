# Bridge fixes — round 8

Two round-8 findings fixed.

- **R8-1 MAJOR** CTFE unary negation now rejects both overflow bounds:
  `value < INT32_MIN || value > INT32_MAX`. Previously only the lower bound was
  checked, so `-A` with `A == INT32_MIN` wrapped to `INT32_MIN` while the
  runtime trapped. Any negation of `INT32_MIN` now emits exactly one `E0305`.
- **R8-2 MINOR** The minimum-literal regression loop now returns a
  distinguishing value (`3` when the constant equals `INT32_MIN`, else `4`) and
  asserts empty stderr, so a compile failure can no longer satisfy the check.

## Regressions

Bridge contract now has 76 checks, adding:

- `-(-2147483648)`, `--2147483648` and `-A` (with `A = INT32_MIN`) each
  rejected with exactly one `E0305`;
- each of the four legal minimum spellings returns `3` and writes no stderr.

## Evidence

`reports/bridge/checks.tsv`: 61/61 PASS.
`reports/bridge/test_counts.tsv`: 9 configurations × 15/15.
`reports/bridge/run_checks.out`: 0 failures.
Bridge contract: 76/76, 0 failures.

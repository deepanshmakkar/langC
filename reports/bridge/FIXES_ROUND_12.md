# Bridge fixes — round 12

One round-12 finding fixed.

- **F12-1 MINOR** `README.md:59-61` still claimed `i32`/`bool` casts and said CTFE
  was not implemented. Reworded to the reviewed bridge surface: only
  `i32 as i32`; other casts and traits are not implemented; restricted root CTFE
  for `i32`/`bool` is implemented. No code or test change.

## Evidence

`reports/bridge/checks.tsv`: 61/61 PASS.
`reports/bridge/test_counts.tsv`: 9 configurations × 15/15.
`reports/bridge/run_checks.out`: 0 failures.
Bridge contract: 105/105, 0 failures.

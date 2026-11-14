# Bridge fixes — round 7

All three round-7 findings fixed in `src/sema/analyzer.cpp`; regressions added to
`tests/bridge/bridge_contract_test.sh`.

- **R7-1** CTFE remainder now rejects `INT32_MIN % -1` before evaluating it,
  matching the runtime trap (`E0305`). The check is in the `Remainder` case of
  `evalConst` next to the existing zero check.
- **R7-2** CTFE negation now parses the operand with `parseLiteral` and accepts
  magnitude `2147483648` with an empty or `i32` suffix, matching
  `analyzeUnary`. Hex, underscore and suffixed minimum spellings are accepted;
  positive out-of-range literals still fail.
- **R7-3** The declared-type check in `evalConstName` now runs while
  `current_file_` is still the definition file, so the `E0301` points at the
  module constant's file and span. Duplicate const/function diagnostics also
  use the item file when present.

## Regressions

Bridge contract now has 66 checks, including:

- `-2147483648 % -1` rejected with exactly one `E0305`;
- `-0x80000000`, `-2_147_483_648`, `-2147483648i32` and `-2147483648`
  evaluate to `INT32_MIN`;
- positive `2147483648` still rejected with `E0305`;
- module `pub const BAD: bool = 5;` reports `mods/badconst.lang:2` in both
  human and JSON output, with no root-file snippet.

## Evidence

`reports/bridge/checks.tsv`: 61/61 PASS.
`reports/bridge/test_counts.tsv`: 9 configurations × 15/15.
`reports/bridge/run_checks.out`: 0 failures.
Bridge contract: 66/66, 0 failures.

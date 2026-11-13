# M3 round-3 fixes

## Findings fixed

### M3R3-01 — minimum-literal HIR shape

`analyzeUnary` consumed the innermost `Negate` for the minimum-literal exception but still
indexed the original chain, re-applying that consumed node and omitting the outermost
negations. The chain now pops the consumed node before lowering, so the runtime HIR carries
the outer/middle spans. Added HIR-shape assertions in `tests/unit/sema_test.cpp`:

- `-(-2147483648)` → one runtime `Unary` at the outer `-`, operand `INT32_MIN`; evaluation
  still traps `integer overflow in unary negation`.
- `- - -2147483648` → outer and middle runtime `Unary` spans, no omitted outer node.
- Direct `-2147483648` remains a single `Integer` HIR node.

### M3R3-02 — unit type position message

`Parser::parseType` now takes the position-specific unit error text. Let annotations pass
`unit locals`; parameters keep `unit parameters`; the cast-skip path uses `unit in this
position`. Added a unit test and contract check asserting `let x: unit` reports E0701 with
“unit locals” and without “unit parameters”.

## Verification

- Debug `ctest --preset debug`: 10/10 pass.
- Full `reports/m3/run_checks.sh`: 53/53 checks PASS, 9 configurations × 10/10.
- `reports/m3/checks.tsv`: 0 failures; `reports/m3/test_counts.tsv`: 9 × 10/10.
- Contract now 24 checks.
- `reports/m3/M3.diff` regenerated from this working tree.

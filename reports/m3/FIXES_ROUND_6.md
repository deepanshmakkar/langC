# M3 round-6 fixes

## Finding fixed

### M3R6-01 — folded INT32_MIN HIR span used the outermost unary

`src/sema/analyzer.cpp`: for `-(-2147483648)`/`- - -2147483648`, the folded minimum-literal
Integer node started at the outer unary instead of the consumed inner `Negate`, so its source
text included enclosing unary/parenthesis text.

Fix: capture `chain.back()->span` before `pop_back()` and use that span start for the folded
Integer node.

`tests/unit/sema_test.cpp` now asserts the folded Integer span text is exactly
`-2147483648` for direct, nested, spaced and triple forms, and checks the exact byte starts
for the nested/triple forms.

## Verification

- Full `reports/m3/run_checks.sh`: 53/53 checks PASS, 9 configurations × 10/10.
- Debug CTest 10/10; nested minimum evaluation still traps `unary negation`.
- `reports/m3/M3.diff` regenerated from this tree.

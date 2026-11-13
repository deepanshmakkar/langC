# M3 review round 2 fixes

Verdict: NEEDS_CHANGES, 0 critical / 1 major / 1 minor.
Result: `reports/m3/REVIEW_ROUND_2.md`.

## M3R2-01 — nested directly-negated minimum literal rejected
- `src/sema/analyzer.cpp` `analyzeUnary`: the minimum-literal exception now applies at the innermost `Negate` regardless of outer unary operators. It forms `INT32_MIN` as the base and removes only that negation from the remaining chain, then applies outer operators normally.
- Forms now accepted (`check` rc 0): `-(-2147483648)`, `- -2147483648`, `-(-2147483648i32)`, `-((-2147483648))`; direct `-2147483648` unchanged.
- Runtime: evaluating `-(-2147483648)` traps with `integer overflow in unary negation`; direct `-2147483648` evaluates to `INT32_MIN`; positive `2147483648` still `E0002`.
- Tests: `tests/unit/sema_test.cpp` `test_nested_min_literal()`; contract `min_nested` and `min_nested_space`.

## M3R2-02 — binary diagnostic span too wide
- `src/sema/analyzer.cpp` `analyzeBinary`: each flattened operation now passes `{current.span.byte_start, right->span.byte_end}` to `checkBinary`, not the enclosing root span.
- `1 + true + 2` now points at `1 + true` (bytes 19–27) instead of the trailing `+ 2`.
- Test: `tests/unit/sema_test.cpp` `test_binary_error_span()` asserts the E0301 primary span.

## Rerun
- `reports/m3/run_checks.sh`: 53/53 checks PASS, 9 configurations × 10/10; format/tidy/sanitizers/instrumentation/release/clean-shell/diff-check pass.
- `tests/m3/semantic_contract_test.sh` now 23 checks.

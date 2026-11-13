# M3 review round 1 fixes

Verdict: NEEDS_CHANGES, 0 critical / 5 major / 4 minor.
Result: `reports/m3/REVIEW_ROUND_1.md`.

## M3-01 — unit locals accepted
- `src/sema/analyzer.cpp` `analyzeLet`: after explicit/inferred type resolution, reject non-`i32`/`bool`/`Error` locals with `E0701`; set HIR type to `Error`.
- Tests: `tests/unit/sema_test.cpp` `test_semantic_rejections` (`let x = ();`), `tests/m3/semantic_contract_test.sh` `unit_local.lang`.

## M3-02 — non-unit call statements accepted
- `src/sema/analyzer.cpp` `analyzeStatementExpression`: require `HirExpr::Kind::Call` and result `Unit`; otherwise `E0701`.
- Tests: `fn f() -> i32 { 7 } fn main() -> i32 { f(); 0 }` unit + contract `nonunit_call.lang`.

## M3-03 — literal range code
- `src/sema/analyzer.cpp` `analyzeInteger`: literal parse/range failures now `E0002`, not `E0303`; non-`i32` suffixes remain parser-level `E0701` (valid v2.1 form excluded by the MVP).
- Tests: `2147483648` unit + contract `literal_range.lang`; `-2147483648` still accepted; `E0303` not present for the range case; `1i64` is covered as excluded-feature `E0701`.

## M3-04 — call shadowing
- `src/sema/analyzer.cpp` `analyzeCall`: resolve callee through lexical scopes first; a local/parameter callee marks the binding used and emits `E0701` (“calling a local value is unsupported”), never falls back to a same-named function.
- Tests: local-shadow call unit + contract `shadow_call.lang`.

## M3-05 — evaluator stack overflow
- `src/sema/evaluator.cpp`: added `evalLinear`, which walks left-deep unary/binary chains iteratively, evaluates the base, then applies operators bottom-up; `applyUnary`/`applyBinary` hold the checked operations. Deep chains no longer consume C++ stack.
- Tests: `test_deep_evaluation` parses/type-checks/evaluates a 100,000-term additive chain and asserts `100001`; it runs under ASan/UBSan in the matrix.

## M3-06 — vacuous call-depth test
- `tests/unit/sema_test.cpp`: renamed `loop` to `recurse`, asserts clean frontend diagnostics, and asserts the trap contains `call depth`.

## M3-07 — W0001 missing
- `src/sema/analyzer.cpp`: `Local` tracks name/span/used; `lookup` marks uses; `warnUnusedScope` emits warning severity `W0001` for unused parameters/locals after each scope, except names beginning `_`; warnings do not set `hasErrors`.
- Tests: `test_unused_warnings` and contract `unused.lang` / `underscore.lang`.

## M3-08 — function item misreported
- `src/sema/analyzer.cpp` `analyzeName`: declared functions in value position emit `E0701` (“function values are unsupported”); genuinely unknown names remain `E0201`.
- Test: `fn main() -> i32 { f }` unit + contract `function_item.lang`.

## M3-09 — evidence overclaim / release asserts
- `CMakeLists.txt`: `langc_sema_tests` compiled with `-UNDEBUG`; the source also undefines `NDEBUG` before `<cassert>`.
- Removed the unsupported “1,000,000-step limits are tested” claim from `reports/m3/REVIEW_REQUEST.md`; the implementation retains the bound but it is not claimed as directly exercised.
- `tests/unit/sema_test.cpp` still uses assertions; contract tests cover boundary semantics. Release CTest executes the same assertions.

## Rerun
- `reports/m3/run_checks.sh`: 53/53 PASS, 9 configurations × 10/10; clang-format, clang-tidy, sanitizers/instrumentation, release, clean-shell CTest, diff-check pass.

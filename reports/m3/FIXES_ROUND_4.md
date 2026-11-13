# M3 round-4 fixes

## Finding fixed

### M3R4-01 — evaluator stack overflow on nested-block recursion

`evalBlock`/`evalExpr` recursed without a depth guard; only function calls were bounded by
`kMaxCallDepth`. A valid function with nested blocks around a recursive call exhausted the
C++ stack before the call-depth trap.

Fix in `src/sema/evaluator.cpp`:
- Added a unified evaluator depth guard (`kMaxEvalDepth = 128`) around `evalBlock` and
  `evalExpr`; exceeding it returns `evaluation depth limit exceeded`.
- Reset the expression/block depth when entering a callee and restore it on return, so the
  existing 1024 call-depth limit remains reachable for ordinary recursion.
- Added `test_nested_block_depth_trap` in `tests/unit/sema_test.cpp`: 64 nested blocks around
  `f()` must parse/analyze cleanly, then trap with a depth message instead of crashing.

## Verification

- Debug `ctest --preset debug`: 10/10 pass.
- Full `reports/m3/run_checks.sh`: 53/53 checks PASS, 9 configurations × 10/10.
- The sema unit test now covers 64 nested blocks under Debug, Release and ASan/UBSan.
- `reports/m3/checks.tsv`: 0 failures; `reports/m3/test_counts.tsv`: 9 × 10/10.
- `reports/m3/M3.diff` regenerated from this working tree.

# M3 round-5 fixes

## Findings fixed

### M3R5-01/M3R5-02 — evaluator stack depth

`evalBlock` recursed for every direct block tail and every call reset the depth counter,
so recursion with nested blocks could exhaust the C++ stack; separately, valid non-recursive
nested blocks were falsely trapped at ~64 levels.

Fix in `src/sema/evaluator.cpp`:
- `evalBlock` now walks direct block tails iteratively, so nested block chains no longer
  consume C++ frames or the depth budget.
- The global evaluator frame budget is 4096 and is no longer reset per call; the 1024
  call-depth limit remains and is reached first for ordinary recursion.
- `test_nested_block_depth_trap` checks recursion with 0, 4, 10, 16, 27, 32, 62, 63 and 64
  nested blocks; each must terminate with a depth trap, not SIGSEGV.
- `test_deep_blocks` checks 512 non-recursive nested block expressions evaluate to 1.
- `test_nested_control_flow` checks 64 nested `if` expressions evaluate and a 200-term
  right-nested additive chain evaluates to 201; valid control flow is not falsely trapped.

### M3R5-03 — reserved declaration names

`src/frontend/parser.cpp`: added `isReservedName` and E0101 rejection for function,
parameter and local declarations of `Self`, `unit`, `never`, `bool`, `i8..str`, `Copy`,
`Drop`, `Fn`, `FnMut`, `FnOnce`. Added `testReservedDeclarations`.

### M3R5-04 — direct minimum literal span

`src/sema/analyzer.cpp`: direct `-2147483648` HIR Integer span now starts at the unary
minus, covering `-2147483648`; nested minimum handling remains. Unit test asserts span text.

## Verification

- Full `reports/m3/run_checks.sh`: 53/53 checks PASS, 9 configurations × 10/10.
- Nested recursion values above, 512-level block chain, reserved declarations and direct
  HIR span all run in `langc_sema_tests` / `langc_frontend_tests` under Debug, Release and
  sanitizer configurations.
- `reports/m3/M3.diff` regenerated from this tree.

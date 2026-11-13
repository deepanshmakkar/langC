# M2 review round 1 — fixes

Round-1 verdict: `NEEDS_CHANGES` (1 critical, 1 major, 3 minor). Full result: `reports/m2/REVIEW_ROUND_1.md`.

| ID | Severity | Finding | Fix | Verification |
|---|---|---|---|---|
| C1 | CRITICAL | Recursive `Expr` destruction stack-overflowed on 100k unary/additive chains. | Added `Expr` custom destructor in `src/frontend/ast.cpp`; teardown walks child expressions/blocks with explicit pending vectors. Declared move-only special members in `include/langc/frontend/ast.h`; added `ast.cpp` to `langc_frontend`. | Contract now checks 100k unary and 100k additive files: rc0, empty stderr, under Debug and all sanitizer/optimization configurations. |
| M1 | MAJOR | Invalid UTF-8 scalars outside strings/comments emitted one E0001 per byte and wrong spans/columns. | `src/frontend/lexer.cpp` fallback uses `utf8ScalarLength`, emits one E0001 over the scalar and advances the full scalar. | Contract JSON test uses `return é;`: exactly one E0001, span 27..29, columns 12..13; passes. |
| m1 | MINOR | Empty character `''` reported E0102 instead of E0003. | `scanCharOrLifetime` emits E0003 for an immediately closed quote and consumes it. | Contract + negative golden `empty_char.lang` assert E0003 and no E0102. |
| m2 | MINOR | `else if` was silently accepted outside the MVP form. | `parseIf` now reports E0701 for `else if` and skips the rejected chain. | Contract + negative golden `else_if.lang` assert rc1 + E0701. |
| m3 | MINOR | `let mut`, `&&`/`||`, shifts and other excluded operators used generic E0101. | `parseLet` reports E0701 for `mut`; `parseExpression` reports E0701 for `&& || & | ^`; `parseRelational` reports E0701 for `<< >>`. | Contract + negative golden `let_mut.lang`, `logical.lang`, `shift.lang` assert rc1 + E0701. |

Rerun after fixes: `reports/m2/run_checks.sh` → 49/49 PASS, 0 failures; 9 configurations × 8/8 tests; format/tidy/sanitizers/diff-check pass. Evidence logs are under `reports/m2/logs/`; `reports/m2/checks.tsv`, `reports/m2/test_counts.tsv`, `reports/m2/run_checks.out`.

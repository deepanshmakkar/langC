# M5 review round 4 — fix

Verdict reviewed: `reports/m5/REVIEW_ROUND_4.md` (NEEDS_CHANGES, 0 critical / 0 major / 1 minor).

- M5-20: `testLoweredBindingsImmutable` now lowers a real `HirParameter` (local 0) plus a let local 1, asserts the parameter survives lowering as `parameter=true` / `mutable_binding=false`, appends a write to the parameter, and asserts exactly one E0409 with message `cannot assign to immutable binding \`param\`` and span `[5,10)`. Reverting the parameter construction in `src/mir/mir.cpp` now fails the test. The false round-3 report claim is corrected.

Verification: debug build, `langc_ownership_tests`, clang-tidy and `ctest --preset debug` 15/15 pass; full gate regenerated in `reports/m5/`.

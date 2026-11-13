# M3 independent review request — round 7

## Milestone and gate
M3 — names, types, typed HIR and reference evaluator.

Gate from `SCOPE.md`:
- single-file name resolution; duplicate/unresolved names `E0202`/`E0201`;
- type checking and local inference for the accepted subset;
- typed HIR with no ill-typed or unsupported construct;
- tree-walking reference evaluator with hand-checkable values and trap behavior;
- no module loader, cross-module visibility, explicit casts, CTFE or trait resolution;
- positive/negative semantic fixtures, evaluator/traps, full M1/M2 regression and quality checks.

## Previous reviews
- Round 1: `NEEDS_CHANGES`, 0 critical / 5 major / 4 minor. Full result: `reports/m3/REVIEW_ROUND_1.md`; fixes: `reports/m3/FIXES_ROUND_1.md`.
- Round 2: `NEEDS_CHANGES`, 0 critical / 1 major / 1 minor. Full result: `reports/m3/REVIEW_ROUND_2.md`; fixes: `reports/m3/FIXES_ROUND_2.md`.
- Round 3: `NEEDS_CHANGES`, 0 critical / 0 major / 2 minor. Full result: `reports/m3/REVIEW_ROUND_3.md`; fixes: `reports/m3/FIXES_ROUND_3.md`.
- Round 4: `NEEDS_CHANGES`, 0 critical / 1 major / 0 minor. Full result: `reports/m3/REVIEW_ROUND_4.md`; fixes: `reports/m3/FIXES_ROUND_4.md`.
- Round 5: `NEEDS_CHANGES`, 1 critical / 2 major / 1 minor. Full result: `reports/m3/REVIEW_ROUND_5.md`; fixes: `reports/m3/FIXES_ROUND_5.md`.
- Round 6: `NEEDS_CHANGES`, 0 critical / 0 major / 1 minor. Full result: `reports/m3/REVIEW_ROUND_6.md`; fixes: `reports/m3/FIXES_ROUND_6.md`.
- All prior findings are claimed fixed. Round-6 fix: folded minimum-literal Integer span starts at the consumed inner `Negate` for nested/spaced/triple forms; tests pin exact source text/starts. Re-check the exact diff, not the claims. Round-5 fixes: iterative direct-block traversal removes the 4–64 nested-block stack overflow and the false 64+ trap; a 4096-frame global evaluator budget (not reset per call) prevents stack exhaustion while valid 64 nested `if`/200-term right-nested expressions evaluate; reserved type/trait declaration names rejected with E0101; direct minimum-literal HIR span includes the unary minus. Round-3/4 fixes remain: minimum-literal lowering consumes the inner `Negate`; position-specific unit text; evaluator depth/call bounds.

## Base and diff
- Base commit: `3a71f95` (`docs(m2): record clean post-commit verification`).
- Exact review diff: `reports/m3/M3.diff`; generated from this working tree with intent-to-add.
- Review the actual diff, not this summary. Confirm `git apply --check -R reports/m3/M3.diff` and that post-images match the working tree.

## Implementation
- `include/langc/sema/{hir,analyzer,evaluator}.h`; `src/sema/{hir,analyzer,evaluator}.cpp`.
- `src/driver/main.cpp` now runs semantic analysis after a clean frontend and merges diagnostics.
- `CMakeLists.txt`: `langc_sema` (`langc::sema`) linked into `langc`; unit/contract tests.
- `tests/unit/sema_test.cpp`: calls/later-defined functions, if/never, factorial recursion, checked overflow/division, minimum `i32` literal, semantic errors, call-depth trap, and 64 nested-block recursion depth trap.
- `tests/m3/semantic_contract_test.sh`: valid semantics, never-returning if branch, direct/nested minimum literals, E0301/E0201/E0202 negatives, wrong arity, incompatible if branches, unsupported frontend E0701, E0002 literal range, unit-local/non-unit-call/shadow/function-item E0701, position-specific unit annotation message, W0001 unused warning and underscore exemption, JSON semantic code, help and M4-only build/run (24 checks).
- `tests/unit/sema_test.cpp` includes a 100,000-term evaluator chain regression (no crash, expected value) and call-depth trap; `-UNDEBUG` plus a source-level `NDEBUG` undef keeps assertions active in Release.
- `tests/m2/frontend_contract_test.sh`: call-nesting fixture corrected from `f()` to `f(x: i32)` so the new semantic pass remains valid; this is a fixture correction, not a weakened M2 check.
- Evaluator checks `i32` add/sub/mul/div/rem/negation overflow, division by zero, signed-min/-1, call-depth limit, and a unified block/expression depth guard (reset at call boundaries).

## Evidence
- `reports/m3/checks.tsv`: 53 checks, 0 failures.
- `reports/m3/test_counts.tsv`: 9 configurations × 10/10 tests.
- `reports/m3/run_checks.out`, `reports/m3/logs/`: full commands/logs.
- `reports/m3/README.md`: environment and result summary.
- Previous milestone evidence: `reports/m2/`, `reports/m1/`.

## Constraints
- Reviewer must not modify the repository.
- Do not trust implementer claims: inspect the exact diff and rerun or spot-check what is needed.
- Return exactly one verdict: PASS, NEEDS_CHANGES, or OWNER_BLOCKER.
- For each finding give severity, file:line, spec reference, evidence, correction and acceptance check.
- Ordinary bugs are NEEDS_CHANGES, not OWNER_BLOCKER.

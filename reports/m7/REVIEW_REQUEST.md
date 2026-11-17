# M7 independent review request

Base: `b8f431a` (M6 docs; M6 code `2511b8d07d5e`).
User authorization: M7 only (`m03209`); owner approved the typed-model engine
boundary on 2026-11-15 (`SCOPE.md` §12, `reports/m7/TRACEABILITY.md`).

## Required verdict

Return exactly `PASS`, `NEEDS_CHANGES` or `OWNER_BLOCKER`, with each finding's
severity, `file:line`, spec reference, evidence, correction and acceptance check.
Do not edit the repository.

## Scope

M7 is generic templates/bounds, coherence, static method lookup,
monomorphization limits, explicit closures and `Fn`/`FnMut`/`FnOnce` state with
per-capture cleanup. Normative references:

- `SCOPE.md:411`
- `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62`
- `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md` §5.4, §13
- `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md` §4.3, §5.7, §10 (E0408), §15 (E0703)

The source frontend remains scalar from the approved bridge and cannot parse
generic/trait/closure syntax. The owner explicitly approved the typed-model
boundary on 2026-11-15 (`SCOPE.md` §12), following the M5/M6 synthetic-pass
precedent. `reports/m7/M7_IMPLEMENTATION.md` and `TRACEABILITY.md` state the
limitation and the deferred source-level work. Judge whether the authorized M7
engine and gate corpus are complete on that boundary.

## Artifacts

- `include/langc/sema/generics.h`, `src/sema/generics.cpp`
- `include/langc/analysis/closure.h`, `src/analysis/closure.cpp`
- `tests/unit/generics_test.cpp` (21 tests)
- `tests/unit/closure_test.cpp` (24 tests)
- `CMakeLists.txt` (new libraries/targets; ctest 18)
- `reports/m7/M7_IMPLEMENTATION.md`, `reports/m7/run_checks.sh`
- `reports/m7/checks.tsv`, `test_counts.tsv`, `logs/`

## Required independent verification

1. Rebuild the exact staged tree in a clean copy; run all 9 configurations and
   count 18/18 tests each.
2. Run `build/debug/langc_generics_tests` (21 tests) and `build/debug/langc_closure_tests` (24 tests),
   plus ASan/UBSan variants.
3. Verify `reports/m7/checks.tsv` has 0 failures and evidence is newer than code.
4. Prove at least: blanket/concrete overlap rejected; disjoint impls accepted;
   monomorphization cycle/depth/instance/code-size limit; `FnOnce` two moved
   captures leaves reverse-ordered residual cleanup once.
5. Inspect for bypasses: no driver/parser changes, no disabled checks, no
   ignored diagnostics, no test that never runs.
6. Verify `M7.diff` identity against the staged tree and `diff.sha256`.

Exact reviewed diff/hash is stated in the reviewer task message after staging.

## Review history

Rounds 1–11 and their fixes are in `REVIEW_ROUND_1.md` … `REVIEW_ROUND_11.md`
and `FIXES_ROUND_1.md` … `FIXES_ROUND_11.md`. Later rounds address flat-name
binding leaks between trait, impl and method parameters, and bound-order
normalization.

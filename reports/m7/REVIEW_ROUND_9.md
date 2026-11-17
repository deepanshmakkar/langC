MILESTONE: M7
VERDICT: **NEEDS_CHANGES**
CRITICAL: 0  MAJOR: 0  MINOR: 2
FINDINGS: M7R9-1 `tests/unit/generics_test.cpp:1026-1035`; M7R9-2 `src/sema/generics.cpp:231`
EVIDENCE: `reports/m7/checks.tsv`; `reports/m7/test_counts.tsv`; `/tmp/agents/m7r9/probe1.out`, `probe4.out`, `probe9b.out`, `generics_debug.out`, `closure_debug.out`

## Identity and gate evidence

- HEAD `b8f431a`; 107 staged files (104 A, 3 M), 0 unstaged, 0 untracked.
- `git diff --cached -- . ':(exclude)reports/m7/diff.sha256' | sha256sum` and `sha256sum reports/m7/M7.diff` both equal `2470a4c19210b1243e58f2d1c84ff5805cacc075c2c5b5c9299d21a8fe5dbfa2`. No repository files were modified.
- `checks.tsv`: 74/74 PASS. `test_counts.tsv`: 9 configurations × 18/18.
- Direct binaries, all five build configs: generics 21 tests, closure 24 tests, rc=0. ASan-linked probe rc=0, no reports. Full 9-config gate not rerun, per instruction.

## Round-8 behavior recheck

- **M7R8-1 PASS.** `f<T>->T` E0304; `f<N>->T` clean; `f<N>->N` E0304. Shadow fixture clean.
- **M7R8-2 PASS.** `S<i32>.g(bool)` found=1/result `bool` for both spellings; `S<i32>.g(i32)` result `i32`; `S::<i32>::new(bool)` found=1/result `S<bool>` for both. Shadow resolution identical.
- **M7R8-3 behavior PASS.** Duplicate trait, inherent and trait-impl `f<T,T>` each E0202=1; single `f<T>` E0202=0.
- **R7/R6 PASS.** R7 `implementsTrait(S<i32>)=1`, `S<bool>=0`; R6 invalid `f(U)->U` E0304, clean `f(i32)->i32` E0304=0; alpha-negative count/bound/result regressions present.
- `implementsTrait` bound/collision probe (Vec/Display) clean; no valid-program leak found.

## Findings

### M7R9-1 — MINOR (regression evidence gap; behavior correct)

- **File:** `tests/unit/generics_test.cpp:1026-1035`; only `:1030` uses `type_parameters = {"T", "T"}`.
- **Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:284` (trait-method generic/bound structure, E0304); `reports/m7/REVIEW_ROUND_8.md:124` explicitly requires “add trait, inherent, and impl method regressions.”
- **Evidence:** the test adds only the **trait declaration** duplicate case. Probe `/tmp/agents/m7r9/probe1.out` proves all three paths report E0202: `dup_trait`, `dup_inherent`, `dup_impl` each E0202=1; `single_T` E0202=0. Archived gate still passes.
- **Correction:** add an inherent-impl `f<T,T>` fixture and a trait-impl `f<T,T>` fixture (trait declares `f<T>`), assert E0202; add a clean single-`f<T>` acceptance case.
- **Acceptance:** all three duplicate cases E0202=1, single `f<T>` E0202=0; reverting the duplicate check makes the inherent/impl cases fail; direct generics test and ctest pass.

### M7R9-2 — MINOR (pre-existing valid-program false rejection in bound comparison)

- **File:** `src/sema/generics.cpp:231` (`left.parameter_bounds != right.parameter_bounds`), inside `sameSignature` `:227-245`.
- **Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:284` requires matching generic parameter/bound **structure**; bounds are conjunctive constraints with no ordering semantics. The engine itself treats them order-insensitively in `boundsSatisfied` `src/sema/generics.cpp:278-292`.
- **Evidence:** `/tmp/agents/m7r9/probe9b.out`: same order `Display,Copy` → E0304=0; trait `Display,Copy` vs impl `Copy,Display` → E0304=1 with `method 'f' does not match the trait signature`; reverse order → E0304=1; missing bound → E0304=1. Thus reordered or duplicate-equivalent bounds are falsely rejected.
- **Correction:** normalize each per-parameter bound list to a set (preserving the outer parameter index; pad missing trailing entries as empty) before comparison; optionally reject duplicate bounds separately.
- **Acceptance:** reversed bound order is clean; missing, extra, and wrong-parameter-position bounds still E0304; add a regression to `generics_test.cpp`.

## Non-blocking observations

- `src/sema/generics.cpp:732-735`: the erase loop iterates `expected.type_parameters` (fresh `$mN` keys), so it never removes trait-parameter keys. Behavior is correct because freshening already isolates method generics; the loop is dead/misleading. Iterate `expected_original.type_parameters` or delete it with a comment.
- `reports/m7/REVIEW_REQUEST.md:57-62` still says review history is Rounds 1–6; rounds 7 and 8 exist. Update the evidence history.
- Generic-context receiver `Wrapper<F>` resolution returns found=0 (`probe2`), a pre-existing limitation, not a round-8 regression; document it if intentional.
- `Self` in impl trait arguments (`impl Tr<Self>`) gives E0302; this is correct under `01_LANGUAGE_SPEC.md:199` (Self restricted to method declarations/implementations), not a finding.

Skipped: full 9-config gate (watchdog risk, per instruction) and source-frontend integration (deferred by M7). Risk: M7R9-2 is a pre-existing typed-model policy question; if bounds are contractually canonicalized before reaching `sameSignature`, it becomes a documentation note rather than a code defect.
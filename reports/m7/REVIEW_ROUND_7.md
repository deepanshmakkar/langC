
📦 [ACP] Compressed m00001–m00105 → 1 block(s), ~58825 tokens saved.
MILESTONE: M7
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: M7R7-1, M7R7-2

## Verification

- Reviewed tree verified: `reports/m7/M7.diff` sha256 = `442934da87e3c5208fc6cb0055f3727e3276deace3a2819c706877cc103a6f96`; staged diff hash matches exactly. Base `b8f431a`; 103 staged files, 0 unstaged; worktree unchanged before/after review.
- Archived gate evidence: `reports/m7/checks.tsv` 74/74 PASS, 0 failures; `reports/m7/test_counts.tsv` 9/9 configurations × 18 tests, 100% pass.
- Direct archived binaries, debug/ASan/UBSan/ASan+UBSan: generics 21/21 and closure 24/24 in every configuration; all rc=0 (`/tmp/agents/m7r6-binaries.txt`).
- Full 9-config rebuild was not rerun per the resume instruction after the watchdog abort. The probes below were freshly compiled from the staged tree; closure verification uses the archived sanitizer binaries.
- M7R6-1 fix passes the exact probe: invalid `impl<U> Tr<i32> for S<U>` with `f(U)->U` → E0304; clean `f(i32)->i32` → no E0304; valid same-name `impl<T> Tr<T> for S` → no E0304, `implementsTrait` i32 true/bool false, `resolveMethod` i32→i32 and bool not found.
- M7R6-2 passes: alpha-renamed no E0304; differing arity, bound, and result each produce E0304 (`/tmp/agents/m7r6-alpha.txt`).
- M7R4/M7R5 rechecks pass: inherent method generics, associated-method bounds/substitution, impl bounds inferred from trait args, nested `Wrapper<T>` bound, trait declaration bounds, unsafe `Drop` rejection. No dead tests: 21/24 definitions are called; no source-completeness overclaim in `M7_IMPLEMENTATION.md`/`TRACEABILITY.md`.

## M7R7-1 — MAJOR: same-name trait/impl parameter overwrite in `implementsTrait`

- **File:** `src/sema/generics.cpp:861`, with bound checks at `:863-865`; public API at `include/langc/sema/generics.h:169-171`.
- **Spec:** `01_LANGUAGE_SPEC.md` §5.4 (trait-impl applicability and parameter bounds, lines 281-286); `SCOPE.md` §12 (per-parameter bounds/coherence).
- **Evidence:** `/tmp/agents/m7r6-probe1.txt`, `/tmp/agents/m7r6-probe2.txt`.
- **Defect:** `implementsTrait` uses one `bindings` map for both namespaces. When a trait parameter and an impl parameter share a name, line 861 overwrites the impl binding before `boundsSatisfied` runs:
  - Valid `impl<U: Display> Tr<i32> for S<U>`: `check()` accepts it (E0304=0), but `implementsTrait(S<bool>, "Tr", {i32})` returns **true** (expected false).
  - Valid `impl<U: Display> Tr<bool> for S<U>`: `implementsTrait(S<i32>, "Tr", {bool})` returns **false** (expected true).
  - Both are false-positive and false-negative results from the public trait-implementation query. `resolveMethod` currently remains correct in these probes because it does not insert trait-parameter bindings after impl bindings, but the same conflation will propagate wherever explicit trait arguments are queried.
- **Correction:** Keep trait-parameter bindings separate from impl/self bindings. Match trait arguments into a copied `trait_bindings` map, evaluate `boundsSatisfied`/`allParametersBound` against the original impl `bindings`, and use `trait_bindings` only for `traitParameterBoundsSatisfied`. Do not overwrite keys already bound to `impl.type_parameters`. Add a regression with a same-name impl parameter, a concrete trait argument, and a bound, covering both true and false directions.
- **Acceptance:** The three probes above return false/true/true respectively; the valid impl still has no E0304; existing same-name R6-1 regression remains green.

## M7R7-2 — MINOR: alpha-equivalence is still name-dependent for shadowed method generics

- **File:** `src/sema/generics.cpp:686-687` and `:708-717` (trait substitutions applied to the whole expected method), `:195-196` (no shadow/duplicate check), `:205-222` (`sameSignature`).
- **Spec:** `01_LANGUAGE_SPEC.md` §5.4 generic parameter/bound structure. The spec does not define generic-name shadowing, but generic identifiers are not semantic, so identical structures must not change validity based on names.
- **Evidence:** `/tmp/agents/m7r6-probe2.txt` → `SHADOW same_name E0304=0 alpha_renamed E0304=1`.
- **Defect:** With `trait Tr<T> { fn f<T>(T) -> T }`, an impl using the same method-generic name `T` is accepted, while the alpha-renamed `impl<M> Tr<M> ... fn f<N>(N) -> N` is rejected. Trait substitution keyed by trait parameter `T` also rewrites the method’s own `T`; `sameSignature` then cannot recover the intended method-generic binding. The engine accepts the shadowed trait declaration silently.
- **Correction:** Either reject shadowed method-generic names against the enclosing trait/impl parameter set in `validSignature` (E0202/E0304), or isolate/alpha-rename method type parameters before applying trait substitutions. Do not leave acceptance dependent on which name is reused.
- **Acceptance:** Both the same-name and alpha-renamed forms are accepted consistently, or both are rejected with a diagnostic at the trait/impl declaration. Add a regression for both forms.

## Scope / limitations

No source parsing/typechecking completeness was claimed; the implementation and traceability documents explicitly defer that work. No additional associated-lookup namespace leak was observed; `resolveAssociated` is intentionally inherent-only. The staged tree was not modified.
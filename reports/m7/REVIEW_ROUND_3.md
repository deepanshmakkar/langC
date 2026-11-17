MILESTONE: M7
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 3  MINOR: 5
FINDINGS: M7R3-1 … M7R3-8
EVIDENCE: `reports/m7/M7.diff`, `reports/m7/checks.tsv`, `reports/m7/test_counts.tsv`, `reports/m7/logs/`, independent rebuild/probes.

Judged at the owner-authorized typed-model engine boundary (`SCOPE.md:411`, §12). Source-level generic/trait/closure parsing and typechecking remain explicitly deferred and are not claimed complete; I found no driver/parser bypass or disabled check.

## Independent verification

1. **Diff identity:** staged diff excluding `M7.diff`/`diff.sha256` hashes to `bb02351448e5a24863b3606a3cea77fdee503716352cca79730deb7f3e8f2e53`, matching `M7.diff` and `diff.sha256`. `git diff --cached --check` clean; worktree/index clean.
2. **Gate:** clean staged-tree rebuild outside the repo; `./reports/m7/run_checks.sh` exit 0, **74/74 checks PASS**, **9 configs × 18/18 ctest**, direct `langc_generics_tests`/`langc_closure_tests` pass in debug, ASan and UBSan.
3. **Tests:** generics **18/18**, closure **22/22** executed; every defined test is called (18 definitions/18 calls, 22/22). No dead/unrun tests.
4. **Capture semantics:** capturing closure is non-Copy/needs-drop; duplicate capture yields one state and one drop; FnOnce residual cleanup is reverse-ordered and exactly once; all-captures-moved leaves no residual drop.
5. **Boundaries:** exact depth 64 accepted / 65 rejected (`E0703`), code size 8192 accepted / 8193 rejected. Mutating `src/sema/generics.cpp:849` from `>=` to `>` and `:887` from `>` to `>=` flips both results, so the boundary tests have teeth.
6. **Deferral:** `reports/m7/TRACEABILITY.md` and `M7_IMPLEMENTATION.md:7-17` explicitly defer source-frontend work; no source-level completeness claim.
7. **Freshness:** repo logs are newer than code; their 16:11 mtime is explained by `run_checks.sh` log normalization and the identical gate reproduces all results.

## Round-2 status

| R2 item | Status | Reason |
|---|---|---|
| R2-1 capturing Copy | FIXED | closure type now carries capture/drop flags |
| R2-2 generic impl substitution | **NOT FIXED** | M7R3-1 |
| R2-3 Self | PARTIAL | accepted/substituted in trait path; inherent result signature remains raw (M7R3-5) |
| R2-4 generic Drop | PARTIAL | valid generic Drop accepted; malformed/overlapping Drop accepted (M7R3-3) |
| R2-5 trait type args | PARTIAL | concrete args checked; generic impl args unsubstituted (M7R3-1) |
| R2-6 duplicate captures | FIXED | one state/drop |
| R2-7 malformed Drop | **NOT FIXED** | M7R3-3 |
| R2-8 boundary tests | PARTIAL | exact depth/code tests present; generic-impl, malformed-impl, call-after-drop and closure-key cases missing |
| R2-9 malformed Type | PARTIAL | `typeName` fixed; malformed impl `self_type` still throws (M7R3-4) |
| R2-10 report overstatement | **NOT FIXED** | M7R3-7 |

## Findings

### M7R3-1 — MAJOR — generic trait-impl arguments are not substituted

**Where:** `src/sema/generics.cpp:726-737` and `:669-679`, root cause `:30-32`.
**Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:282-287` (§5.4 requires substituting `Self` and impl type parameters); `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62`; `SCOPE.md:411`.
**Evidence:** with `impl<T> Tr<T> for S<T>` and `fn f(&self, x: T)`, `check()` returns 0 diagnostics, but:
- `resolveMethod(S<i32>, "f", {bool})` → found
- `resolveMethod(S<i32>, "f", {i32})` → found, returned parameter still `Parameter`
- `implementsTrait(S<i32>, "Tr", {bool})` → true
- `implementsTrait(S<i32>, "Tr", {i32})` → true
- omitted trait args → true; `S<bool>: Tr<i32>` → true

The trait path binds the trait parameter to raw `impl.trait_arguments[i]` and overwrites the receiver-derived binding; `unify` then treats the remaining `Parameter` as a wildcard. This is a silent type-soundness failure, not a missing test. The new test at `tests/unit/generics_test.cpp:555-590` uses a concrete `Tr<i32> for S<i32>` impl, so it does not cover this.

**Correction:** derive substitutions by matching `impl.self_type` against the receiver, apply `substitute` to each `impl.trait_arguments[i]` before binding/unifying, never overwrite an existing concrete binding, and apply the same substitution in `implementsTrait` before comparing requested trait arguments. Reject wrong/omitted arity explicitly.

**Acceptance:** the probe above gives `{i32}` found with concrete `i32` parameter, `{bool}` not found, `implementsTrait(S<i32>,Tr,{i32})=true`, `{bool}=false`, `S<bool>:Tr<i32>=false`; add this as a regression test.

### M7R3-2 — MAJOR — impl and method bounds are ignored during lookup

**Where:** `src/sema/generics.cpp:684-763` (`resolveMethod` never checks `parameter_bounds`) and `:621-680` (`implementsTrait` checks no bounds).
**Spec:** `01_LANGUAGE_SPEC.md:282-287`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62`.
**Evidence:** `impl<T: Display> Tr for S<T>` and `impl<T: Display> S<T>` both produce `check()` count 0, yet `resolveMethod(S<bool>, "f")` and the inherent method return found, and `implementsTrait(S<bool>, "Tr")` is true. Function-level bounds do work: `id<T: Display>(bool)` monomorphization emits `E0304`. The engine applies bounds only at monomorphization, not when selecting an impl/method, so an inapplicable impl can be selected and later never rejected.

**Correction:** after binding impl/method type parameters, evaluate `parameter_bounds` with `implementsTrait` (recursively for supertraits) before accepting a candidate; reject the candidate if a bound is unmet. Apply the same rule in `resolveAssociated`.

**Acceptance:** with no `Display<bool>` impl, `S<bool>` finds neither trait nor inherent bound method and `implementsTrait(S<bool>,Tr)=false`; `S<i32>` is found when `Display<i32>` exists; a method-level bound behaves identically.

### M7R3-3 — MAJOR — Drop validation and coherence are bypassed

**Where:** `src/sema/generics.cpp:469-480` — the `Drop` branch runs `dropImplShape`/duplicate-name check and then `continue`, skipping `validType`, arity/type-parameter validation, orphan checks, bounds, signature checking and overlap detection. Duplicate detection is only a `typeName` string set.
**Spec:** `01_LANGUAGE_SPEC.md:287` (“at most one applicable implementation per concrete type”), `:284`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62`; R2-4/R2-7 acceptance.
**Evidence:** all of the following are accepted with `check()` count 0, and `implementsTrait` returns true:
- `impl<T> Drop for Foo<X>` with unknown `X` (no `E0302`), `implementsTrait(Foo<i32>, "Drop")`
- `impl Drop<i32> for Foo<i32>` with a spurious trait argument
- overlapping `impl<T> Drop for Foo<T>` plus `impl Drop for Foo<i32>` (no `E0304`), `implementsTrait` true

A byte-identical duplicate does produce `E0304`, but `implementsTrait(Foo<i32>,"Drop")` is still true.

**Correction:** remove the blanket `continue`; run the normal type/arity/parameter/orphan/bounds validation for Drop self types and arguments, reject duplicate/overlapping Drop impls using structural substitution + `unify` (not string names), and make `implementsTrait` return false when more than one Drop impl matches. Preserve the valid local generic Drop acceptance.

**Acceptance:** each malformed/overlapping case above returns the appropriate `E0302`/`E0304` and `implementsTrait=false`; valid `impl<T> Drop for Foo<T>` remains accepted with exactly one applicable impl.

### M7R3-4 — MINOR — malformed impl `self_type` throws instead of diagnosing

**Where:** `src/sema/generics.cpp:498-501` — orphan traversal executes `outer_type = outer_type.arguments.at(0)` without checking empty arguments.
**Spec:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62`; R2-9 acceptance (“all probes return diagnostics without throwing”).
**Evidence:** `TraitImpl` with `self_type.kind = Reference` and empty arguments throws:

`vector::_M_range_check: __n (which is 0) >= this->size() (which is 0)`

`tests/unit/generics_test.cpp:613-628` only exercises a malformed function parameter, not a malformed impl self type.

**Correction:** guard empty `arguments` before traversal, or skip orphan traversal when `validType` already rejected the type; never call `.at(0)` on an empty vector.

**Acceptance:** empty-argument `Reference`/`Array` impl self types return `E0302` from `check()`, and `resolveMethod`/`implementsTrait` do not throw.

### M7R3-5 — MINOR — inherent method lookup returns an unsubstituted signature

**Where:** `src/sema/generics.cpp:721` — `result.signature = inherent.front();` stores the raw declaration. The trait path substitutes at `:755-762`.
**Spec:** `01_LANGUAGE_SPEC.md:284`; R2-2/R2-3.
**Evidence:** for inherent `fn f(&self, x: S<T>) -> T` and `fn g(&self) -> Self` on `S<i32>`, `resolveMethod` returns found but the result signature still has `Parameter` kinds for the parameter/result (including raw `Self`). The test at `tests/unit/generics_test.cpp:555-590` asserts only `found`, not signature contents.

**Correction:** apply the accumulated `Substitutions` to the selected inherent signature before storing it, exactly as the trait path does.

**Acceptance:** `S<i32>` inherent `f` returns parameter/result kind `Nominal<i32>`; `Self` result becomes `S<i32>`; the test asserts kinds, not just lookup success.

### M7R3-6 — MINOR — `call()` after `dropEnvironment()` is not rejected

**Where:** `src/analysis/closure.cpp:155-173` — `call()` checks `consumed`, FnOnce call count and mutable binding, but not capture initialization/dropped state; `:190-204` drops captures without marking the environment dropped.
**Spec:** `02_OWNERSHIP_AND_BORROWING.md` §4.3 (FnOnce cleanup/consumption); `01_LANGUAGE_SPEC.md:469-470`; M7 explicit closure cleanup.
**Evidence:** a needs-drop capture, then `dropEnvironment()`, then `call({300,301})`: diagnostics 0, `consumed=false`, `calls=1`, with one prior drop. `M7_IMPLEMENTATION.md:63-66` claims “Use after drop or consumption is E0402.” `tests/unit/closure_test.cpp:230-237` tests only `use()` after drop, never `call()`.

**Correction:** track an explicit `environment_dropped_` flag (or derive from all capture states) and reject `call()` with `E0402` after the environment has been dropped; keep `use()`’s existing behavior. Add Fn and FnOnce variants.

**Acceptance:** `call()` after `dropEnvironment()` emits `E0402`, performs no additional drops, and does not increment `calls`; the existing use-after-drop tests remain green.

### M7R3-7 — MINOR — tests and reports still overstate the verified behavior

**Where:** `tests/unit/generics_test.cpp:555-590` (concrete trait impl only), `:613-628` (malformed function parameter only), `:247-320` (Drop tests omit overlap/unknown params/spurious args); `tests/unit/closure_test.cpp:230-237` (no call-after-drop); `reports/m7/M7_IMPLEMENTATION.md:30-31,39-43,63-66,82`; `reports/m7/FIXES_ROUND_2.md:9-18`.
**Spec:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62`; review requirement that evidence support claims.
**Evidence:** `M7_IMPLEMENTATION.md:39-43` claims bounds for “functions, traits, impls and methods” and method lookup; `:82` claims generic impl substitution; `:63-66` claims use-after-drop is `E0402`; `FIXES_ROUND_2.md:9-18` says R2-2…R2-7 are fixed. The probes above show those statements are not all true.
**Correction:** fix the underlying findings, then narrow or remove claims that are not covered; add failing-before/passing-after tests for M7R3-1…M7R3-6 and M7R3-8 rather than claiming closure by inspection.
**Acceptance:** every claimed R2 fix has a corresponding negative test whose failure mode is demonstrated; report statements match executable evidence; no “all fixed” language while M7R3-1/2/3 remain.

### M7R3-8 — MINOR — closure types collapse in monomorphization keys

**Where:** `src/sema/generics.cpp:241-247` (`instanceKey` uses `typeName`), `:344-352` (`Closure` `typeName` returns only `Fn`/`FnMut`/`FnOnce`); contrast `:60-63` (`operator==` includes `closure_has_captures` and `closure_needs_drop`).
**Spec:** `01_LANGUAGE_SPEC.md:466-470` (monomorphization and closure types); `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62`.
**Evidence:** `Type::closure(Fn,true,false)` and `Type::closure(Fn,true,true)` compare unequal, but both name to `Fn`. Instantiating `run<T>` with the first creates 1 instance; the second returns **0 instances** and code size 0 because `package_instances_` already contains `run|Fn`. Distinct closure types that differ in capture/drop metadata are silently treated as the same instantiation.

**Correction:** make the instance key lossless, including closure capture/drop flags, or extend `typeName` for closures. Ensure `matchType`/`unify` use the same identity semantics so lookup and instantiation agree.

**Acceptance:** the two closure arguments above produce two distinct instances (or an explicit, documented same-type decision); the instance budget counts both; add a regression test.

## Bottom line

The exact depth/code-size boundaries, capture state machine, duplicate-capture handling and residual cleanup are solid, and the build/test evidence is reproducible. However, **M7R3-1, M7R3-2 and M7R3-3 are unresolved generic/coherence defects**: a generic trait impl accepts the wrong concrete trait argument, impl/method bounds are ignored, and malformed/overlapping Drop impls are accepted. These directly contradict R2-2, R2-4, R2-5 and R2-7, so the correct verdict is **NEEDS_CHANGES**, not PASS and not OWNER_BLOCKER.

No repository files were modified.
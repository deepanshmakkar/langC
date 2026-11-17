MILESTONE: M7
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 8  MINOR: 1
FINDINGS: M7R4-1 .. M7R4-9
EVIDENCE: `reports/m7/M7.diff` (sha256 `0c6ceb0020724eb4e730a85bdf623136727f8841340bde486285a3891d9b83f7`), `reports/m7/checks.tsv`, `reports/m7/test_counts.tsv`, `reports/m7/logs/`, independent clean-copy rerun and ASan/UBSan probes.

## Independent verification

1. **Diff identity — PASS.** Staged diff excluding `reports/m7/M7.diff` and `diff.sha256` hashes to `0c6ceb0020724eb4e730a85bdf623136727f8841340bde486285a3891d9b83f7`, identical to `M7.diff` and `diff.sha256`. `git diff --cached --check` rc 0; worktree clean before checks.
2. **Clean rebuild — PASS.** Full tree copied outside `/tmp`; `./reports/m7/run_checks.sh` rc 0, **0 failures**, 9 configurations × **18/18**, direct debug/ASan/UBSan generics and closure binaries present and runnable. Generics prints 20; closure prints 24 but only **23 tests are defined and called** (see M7R4-7).
3. **M7R3-1 — PASS.** `impl<T> Tr<T> for S<T>`: `resolveMethod(S<i32>,"f",{bool})` not found; `{i32}` found with `i32` parameter and `S<i32>` result; `implementsTrait` respects trait arguments and rejects omitted/wrong arguments.
4. **M7R3-2 — PASS for the requested cases.** `impl<T: Display> Tr for S<T>` and inherent `impl<T: Display> S<T>` reject `S<bool>`, accept `S<i32>`; method-level `M:Display` rejects `bool`. Residual bound gaps remain: M7R4-2, M7R4-6, M7R4-9.
5. **M7R3-3 — PASS for the requested cases.** Unknown `Foo<X>`, spurious `Drop<i32>`, and generic/concrete Drop overlap are diagnosed with E0304; valid generic local Drop is accepted; `implementsTrait` is false for invalid/overlap. Residual: unsafe `drop` still accepted (M7R4-4).
6. **M7R3-4/5/6/8 — PASS except noted.** Malformed empty-reference impl self returns E0302 without throwing; inherent `S<i32>` returns `i32`/`S<i32>`; call after `dropEnvironment` returns E0402 with no calls/extra drops; two closure instances differing in flags are distinct. Residual: `use()` after drop for Copy captures (M7R4-5); target-impl closure match ignores the drop flag (M7R4-3).
7. **No dead tests/bypass found; evidence overclaimed.** All 20 generics and 23 closure test functions are called; no disabled diagnostics observed. `reports/m7/REVIEW_ROUND_3.md` is missing (M7R4-8), and the 24-test claim is false (M7R4-7).
8. **No OWNER_BLOCKER.** These are ordinary in-scope defects/evidence gaps.

## Findings

### M7R4-1 — MAJOR: method-level generic bindings are discarded during signature substitution
- **File:line:** `src/sema/generics.cpp:744` (`matches` takes `Substitutions bindings` by value), `:769-775` (inherent), `:824-830` (trait).
- **Spec:** `01_LANGUAGE_SPEC.md:284-285` — signatures must substitute `Self`, impl type parameters, and generic parameter structure; method resolution.
- **Evidence:** independent probe: `resolveMethod(S,"g",{i32})` for `fn g<M>(m: M) -> M` returns `found=true`, `param=M result=M` (expected `i32/i32`). Trait-method generic probe returns `param=T result=T` for `f(i32)`.
- **Correction:** have `matches` commit the bindings it infers (return an optional substitution map, or pass by reference and commit only on success), then build the resolved signature from the committed map.
- **Acceptance:** `g` resolves to `i32/i32`; trait method generic resolves to concrete parameter/result; regression test added and passing.

### M7R4-2 — MAJOR: `resolveAssociated` ignores impl/method bounds and does not substitute method generics
- **File:line:** `src/sema/generics.cpp:852-877`; only `matchType(impl.self_type, receiver)` is checked; no `boundsSatisfied`; parameters use `unify` without binding method generics; outer bindings are used for substitution.
- **Spec:** `01_LANGUAGE_SPEC.md:284-285`; E0304 for unsatisfied/ambiguous bounds.
- **Evidence:** probe `resolveAssociated(S<bool>,"new",{i32})` is found; `{bool}` argument is found despite `M:Display`; good call returns `param=M result=S<i32>` (expected `i32/S<i32>`).
- **Correction:** mirror `resolveMethod`: check impl bounds after self matching, bind method generic parameters with `matchType`, check method bounds, and substitute with the committed bindings.
- **Acceptance:** `S<bool>` and `bool` argument are not found; `S<i32>`/`i32` is found with `param=i32 result=S<i32>`; tests cover all three.

### M7R4-3 — MAJOR: `matchType` ignores `closure_needs_drop`, collapsing distinct closure types
- **File:line:** `src/sema/generics.cpp:104-106`; compare `unify` at `:60-63` and `instanceKey` at `:264`, both of which include the drop flag.
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:117` (per-capture drop flag is part of closure state); `01_LANGUAGE_SPEC.md:284` (coherence/applicability).
- **Evidence:** probe `implementsTrait(A<Fn drop=false>, "Tr")` matches an impl for `A<Fn drop=true>` (`true`, expected `false`).
- **Correction:** add `pattern.closure_needs_drop == actual.closure_needs_drop` to the Closure case of `matchType`.
- **Acceptance:** the cross-flag match is false both directions; identical flags still match; regression test for impl selection/overlap.

### M7R4-4 — MAJOR: unsafe `drop` method passes Drop validation
- **File:line:** `src/sema/generics.cpp:233-238` (`dropImplShape` omits `unsafe_fn`); accepted at `:498`.
- **Spec:** `01_LANGUAGE_SPEC.md:287` — “exact safe `fn drop(&mut self)` method form”; `:284` requires matching `unsafe` qualification; E0304/E0406.
- **Evidence:** probe with `unsafe fn drop(&mut self)` gets no diagnostics and `implementsTrait(Foo<i32>,"Drop") == true`.
- **Correction:** require `!impl.methods.front().unsafe_fn` in `dropImplShape`; diagnose E0304/E0406.
- **Acceptance:** unsafe Drop is diagnosed and not implemented; valid safe Drop remains accepted.

### M7R4-5 — MAJOR: use after `dropEnvironment()` is accepted for Copy/non-drop captures
- **File:line:** `src/analysis/closure.cpp:96-116` (`use()` never checks `dropped_`), `:194-210` (`dropEnvironment` clears `initialized` only for `needs_drop` captures).
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:117` and `:256` (per-capture state/drop flags); E0402; contradicts `reports/m7/M7_IMPLEMENTATION.md:62` (“Use after drop or consumption is E0402”).
- **Evidence:** probe with `Copy` capture: `dropEnvironment(); use("a", Read)` produces no E0402.
- **Correction:** check `dropped_` at the top of `use()` and diagnose E0402 for any capture after the environment is dropped.
- **Acceptance:** Copy and non-drop captures also report E0402 after drop; no calls/drops are added; regression test.

### M7R4-6 — MAJOR: bounds on impl parameters inferred only from trait arguments are skipped
- **File:line:** `src/sema/generics.cpp:720-729` (`implementsTrait`), `:802-816` (`resolveMethod` trait branch), root cause `boundsSatisfied` at `:246`.
- **Spec:** `01_LANGUAGE_SPEC.md:284-285`; E0304.
- **Evidence:** corrected probe with `impl<T:Display> Tr<T> for S` (S non-generic): `check_diags=0`, `implementsTrait(S,Tr,{bool}) == true` (expected false), and `resolveMethod(S,"f",{bool})` is found with `param=T`.
- **Correction:** when an impl trait argument is an impl `Parameter`, bind it to the requested concrete trait argument with `matchType` before checking bounds; do not let unresolved parameters satisfy bounds. Consider rejecting unconstrained impl parameters.
- **Acceptance:** `Tr<bool>` and `resolveMethod(...,{bool})` are false; `Tr<i32>`/`{i32}` remain true; tests cover both APIs.

### M7R4-7 — MAJOR: closure test count is overclaimed (24 printed vs 23 defined)
- **File:line:** `tests/unit/closure_test.cpp:326` hardcodes `24 tests passed`; the file defines and calls 23 test functions. `reports/m7/M7_IMPLEMENTATION.md:89` and `reports/m7/test_counts.tsv` repeat 24; logs repeat the hardcoded line.
- **Spec/process:** `AGENTS.md` milestone loop step 2 (counts/logs) and step 7 (never claim an unrun check); `reports/m7/REVIEW_REQUEST.md` requires 24.
- **Evidence:** function count and `main` call list are 23; the missing case is the Copy-capture use-after-drop test that would have caught M7R4-5.
- **Correction:** add the missing regression test(s), then update the printed count and all reports/logs; or correct the count to the actual number if no test is added.
- **Acceptance:** printed count equals defined+called test count; `test_counts.tsv`, implementation report, and logs agree; ctest remains 18/18.

### M7R4-8 — MINOR: round-3 review evidence is missing
- **File:line:** `reports/m7/FIXES_ROUND_3.md:5` references `REVIEW_ROUND_3.md`, but the file is absent from `reports/m7/` (`cat` returns ENOENT).
- **Spec/process:** `AGENTS.md` required loop step 4 — save the full review result under `reports/<milestone>/`.
- **Evidence:** `ls reports/m7` lists only `REVIEW_ROUND_1.md` and `REVIEW_ROUND_2.md`.
- **Correction:** save the full round-3 review result at `reports/m7/REVIEW_ROUND_3.md`.
- **Acceptance:** file exists with findings/verdict and the reference resolves.

### M7R4-9 — MAJOR: trait declaration parameter bounds are never enforced on impls
- **File:line:** `src/sema/generics.cpp:513-523` validates impl trait-argument types/arity but not `trait->parameter_bounds`; `:704-737` (`implementsTrait`) and `:802-816` (`resolveMethod`) never check the trait’s own parameter bounds.
- **Spec:** `01_LANGUAGE_SPEC.md:282-284` (traits have generic bounds; impl must satisfy them).
- **Evidence:** probe `trait Tr<U: Display>` with `impl Tr<bool> for S` and no `Display for bool`: `check_diags=0`, `implementsTrait(S,Tr,{bool}) == true` (expected E0304/false).
- **Correction:** after binding trait arguments, check each requested concrete trait argument against `trait->parameter_bounds`; also diagnose invalid trait arguments at impl declaration time.
- **Acceptance:** `impl Tr<bool> for S` is diagnosed E0304 when `bool: Display` is absent; `implementsTrait(S,Tr,{bool})` is false; `Tr<i32>` remains true.

## Verdict summary

The round-3 fixes are real for the exact probes requested: R3-1/R3-2/R3-3-core/R3-4/R3-5/R3-6-call/R3-8-instance-key pass, and the rebuild is clean. However, the engine still has eight major correctness gaps — unresolved method generics, associated-lookup bounds, closure drop-flag identity, unsafe Drop, Copy-capture use-after-drop, two bound-enforcement gaps, and a false test count — plus one missing review artifact. `NEEDS_CHANGES`.

I checked the exact staged tree and code paths; I did not run mutation testing or prove the absence of every possible bypass, and the custom probe was not saved inside the repo (reviewer is read-only).
M7 round-5 review: **NEEDS_CHANGES** — 0 critical / 3 major / 0 minor. No owner blocker.

```text
MILESTONE: M7
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 3  MINOR: 0
FINDINGS: M7R5-1, M7R5-2, M7R5-3
EVIDENCE: reports/m7/M7.diff; reports/m7/diff.sha256; reports/m7/checks.tsv;
          reports/m7/test_counts.tsv; reports/m7/logs/; reports/m7/REVIEW_ROUND_3.md;
          /tmp/agents/m7verify/{home_run.out,home_checks.tsv,home_test_counts.tsv,
          probe.out,sigprobe.out,boundprobe.out}
```

## Required checks

1. **Diff identity — PASS.** 99 staged paths; hash of the staged tree excluding `reports/m7/diff.sha256` is `37726efbed72ab574de294f247dec75436deeb1f18ca93866a5b4aebeaa283a1`, byte-identical to `reports/m7/M7.diff` and `diff.sha256`. `git diff --cached --check` rc0; no unstaged tracked changes. `M7.diff` is ignored by `.git/info/exclude:25`. `2511b8d` exists in history; merge-base with base `b8f431a` is `b8f431a`.
2. **Clean rebuild/gate — PASS.** Rebuilt the exact source tree outside `/tmp` in `/home/debianuser/m7home`: `run_checks.sh` rc0, **74/74 PASS, 0 failures, 9 configurations × 18/18**, including direct debug/ASan/UBSan/ASan+UBSan generics and closure binaries. Evidence: `/tmp/agents/m7verify/home_run.out`, `home_checks.tsv`, `home_test_counts.tsv`.
3. **M7R4-1 — PASS.** `resolveMethod(S,"g",{i32})` yields parameter/result `i32`; `bool` not found.
4. **M7R4-2 — PASS.** `resolveAssociated(S,"new",{i32})` yields parameter `i32`, result `S`; `bool` rejected; impl/method bounds enforced.
5. **M7R4-3 — PASS.** Closure `A<Fn, capture, needs_drop=true>` does not match the same closure with `needs_drop=false`, in either direction.
6. **M7R4-4 — PASS.** `unsafe fn drop(&mut self)` produces E0304 and `implementsTrait=false`; safe generic local `Drop` is accepted.
7. **M7R4-5 — PASS.** Copy/non-drop capture use after `dropEnvironment()` is E0402; no extra drop, no call.
8. **M7R4-6 — FAIL.** Different-named trait/impl parameters pass, but the required same-name form `trait Tr2<T>` + `impl<T:Display> Tr2<T> for R` passes `check()` and `implementsTrait(...,i32)`, yet `resolveMethod(R,"f",{i32})` returns `found=false`. This is finding M7R5-1.
9. **M7R4-7 — PASS.** 21/24 test definitions and 21/24 calls; direct debug/ASan/UBSan logs report 21/24; `test_counts.tsv` reports 9×18/18 and reports agree.
10. **M7R4-8 — PASS.** `reports/m7/REVIEW_ROUND_3.md` exists (133 lines; 0 critical/3 major/5 minor; M7R3-1..8; 18/22 counts) and its content matches the round-3 reviewer output. File provenance cannot be cryptographically authenticated.
11. **M7R4-9 — PASS.** `impl Tr<bool> for S` without `Display for bool` is E0304 and `implementsTrait=false`; `Tr<i32>` is valid.
12. **No dead tests/disabled diagnostics/overclaim — PASS with one report caveat.** No TODO/FIXME/#if0/skip markers in the reviewed sources/tests; all 21/24 tests are called. `reports/m7/M7_IMPLEMENTATION.md:7-17`, `:91-92`, `reports/m7/TRACEABILITY.md:23-35`, and `reports/m7/FIXES_ROUND_4.md:31-33` explicitly defer source-frontend generics/traits/closures and make no source-completeness claim. However, `reports/m7/FIXES_ROUND_4.md:20-23` overstates M7R4-6 (see M7R5-1).

## Findings

### M7R5-1 — MAJOR — same-named trait/impl type parameter breaks trait method resolution

**Where:** `src/sema/generics.cpp:878-887` pre-binds `bindings[trait->type_parameters[i]] = substitute(impl.trait_arguments[i], bindings)`, storing the raw `Parameter T`; `src/sema/generics.cpp:69-79` then rejects the concrete argument because `bindings["T"]` already exists as `Parameter T`.
**Test gap:** `tests/unit/generics_test.cpp:787` names the trait parameter `U` while the impl uses `T`; `:814-819` asserts only that different-name form.
**Overclaim:** `reports/m7/FIXES_ROUND_4.md:20-23` claims `impl<T: Display> Tr2<T> for R` resolves concrete parameter/result; the same-name probe disproves it.
**Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:284-285` — method matching after substituting `Self` and impl type parameters; inherent-first then exactly one applicable trait impl.
**Evidence:** `/tmp/agents/m7verify/probe.out`:
```text
PASS M7R4-6 same-name trait/impl program has no E0304
PASS M7R4-6 implements Tr2<i32>
PASS M7R4-6 not Tr2<bool>
PASS M7R4-6 omitted args false
FAIL M7R4-6 same-name resolveMethod found
PASS M7R4-6 same-name bool not found
PASS control different-name resolveMethod i32
```
**Correction:** keep trait-parameter bindings in a separate namespace from impl/method bindings, or defer trait-parameter binding until after method arguments are matched. Never store an unresolved `Parameter` as a fixed binding; use the committed substitution only for resolved types.
**Acceptance:** the same-name probe resolves `f(i32)` with parameter/result `i32`, rejects `bool`, and leaves `check()`/`implementsTrait` behavior unchanged; add a regression test using the same trait/impl parameter name.

### M7R5-2 — MAJOR — valid alpha-renamed method generics are rejected

**Where:** `src/sema/generics.cpp:205-209` — `sameSignature` compares `left.type_parameters == right.type_parameters` and raw `parameter_bounds` by name; `src/sema/generics.cpp:643-659` substitutes only `Self` and trait arguments, not method generic parameters.
**Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:284` — the impl method must match the trait method's parameter/result after substitution and its “generic parameter/bound structure”; generic parameter identifiers are not semantically significant.
**Evidence:** `/tmp/agents/m7verify/sigprobe.out`:
```text
alpha check E0304=1 total=1
  E0304 method `f` does not match the trait signature
same-name check E0304=0 total=0
trait-bound lookup i32 found=1 result=i32; bool found=0
```
A trait `fn f<M: Display>(m: M) -> M` and an impl `fn f<N: Display>(n: N) -> N` should be structurally equal, but the impl is rejected.
**Correction:** compare method signatures modulo alpha-renaming: map method type parameters positionally, check equal arity and equivalent bound structure after mapping, and substitute both parameter and result types consistently.
**Acceptance:** `sigprobe` alpha case has E0304=0; a method with a different bound or arity still produces E0304.

### M7R5-3 — MAJOR — valid generic trait argument bound is rejected

**Where:** `src/sema/generics.cpp:586` calls `implementsTrait(argument,bound)` for non-`Parameter` trait arguments; `implementsTrait` at `:798-800` calls `allParametersBound`, which at `:260-268` rejects any impl parameter still bound to a `Parameter`. `traitParameterBoundsSatisfied` at `:270-287` therefore rejects `Wrapper<T>` even when `impl<T: Display> Display for Wrapper<T>` exists. The direct-parameter path at `:575-591` accepts a declared bound, so behavior is inconsistent.
**Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:284` — bounds must be enforced after substitution; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62` requires positive generic/trait fixtures.
**Evidence:** `/tmp/agents/m7verify/boundprobe.out`:
```text
A nested bounded arg: E0304=1 total=1
  E0304 trait argument `Wrapper<T>` does not satisfy `Display`
```
for the valid pair:
```cpp
impl<T: Display> Tr<Wrapper<T>> for R
impl<T: Display> Display for Wrapper<T>
```
**Correction:** prove the trait-argument bound from the enclosing impl's parameter bounds and a matching generic `Display` impl, or defer the bound check to monomorphization when the argument contains unresolved impl parameters. Do not treat unresolved parameters as satisfiable, and do not require them to be concrete at declaration time.
**Acceptance:** the `Wrapper<T>` case has no E0304; a `Wrapper` without any `Display` impl still produces E0304.

## Conclusion

The exact staged tree is byte-identical to the reviewed diff, the clean gate is reproducible with 0 failures, and the round-4 fixes for M7R4-1 through M7R4-5 and M7R4-9 hold independently. **M7R4-6 is not complete for the required same-name `Tr2<T>` form**, and two further valid generic signatures are falsely rejected. These are ordinary in-scope engine defects, so the verdict is **NEEDS_CHANGES**, not `OWNER_BLOCKER`. No repository files were modified.
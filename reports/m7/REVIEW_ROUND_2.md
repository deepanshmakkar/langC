I'll start by orienting in the repository and verifying the claimed diff identity.Diff identity verified (`26599389…512d`, index clean vs worktree). Filesystem is read-only except `/dev/shm` and `/home` tmpfs — I'll build the clean copy in `/home`. Let me read the evidence.MILESTONE: M7
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 4  MINOR: 5

## Identity and independent evidence

- Verified staged diff hash `265993899097177f9636f13e1652c1b115eed6e925f458280dcb45e71580512d` against `reports/m7/M7.diff` and `reports/m7/diff.sha256`; index matches worktree; base `b8f431a`.
- Rebuilt the exact copied tree in `/tmp/agents/m7review` (no repository `build/` artifacts), with both compilers and all variants: gcc and clang × debug/release/asan/ubsan/asan-ubsan. All **10/10 configurations passed ctest 18/18**, and both unit binaries printed **16/21 tests passed** in each. Evidence: `/tmp/agents/m7review/evidence/*.log`.
- `reports/m7/checks.tsv` has 75 lines = header + 74 checks, all recorded PASS; `run_checks.sh` contains 74 dynamic checks. `test_counts.tsv` has 9 recorded configs, all 18/18. Log mtimes are uniformly `14:37:56` because `run_checks.sh` normalizes trailing whitespace with `sed -i`; this is not stale evidence. `test_counts.tsv` at `14:29` is consistent with being written before the long post-ctest checks.
- Clean-copy source hashes match the repository: `src/sema/generics.cpp` `f7da174c…`, `src/analysis/closure.cpp` `f3640052…`.
- No repository writes were made; only `/tmp/agents/m7review` was used.

## Round-1 fix verification

- **F2 fixed**: callee-side `dropResidual()` runs once in reverse capture order, caller `dropEnvironment()` is a no-op after consumption, and use-after-consumption/drop returns E0402. The reverse-order mutation was caught at `tests/unit/closure_test.cpp:141`.
- **F3 fixed in behavior, incomplete in evidence**: defaults are 10,000 instances / 64 depth / 8,192 code size; budgets are package-cumulative; 10,001st instance and 8,193 code size produce E0703. Default code-size and exact depth-boundary tests are missing (finding 8).
- **F4 partially fixed**: valid non-generic local `Drop` is accepted; malformed/foreign/duplicate/extra/missing cases are rejected. Generic `impl<T> Drop for Foo<T>` is still wrongly rejected (finding 4).
- **F5 partially fixed**: `Drop` bounds require an actual impl for non-generic types, but `implementsTrait("Drop")` does not revalidate impl shape (finding 7).
- **F6 fixed**: `Vec`/`String` are non-Copy and needs-drop.
- **F7 partially fixed**: receiver kind, argument count/types, and trait scope are enforced; impl type parameters and `Self` are not substituted correctly (findings 2–3).
- **F8 fixed**: per-parameter bounds are enforced.
- **F9 fixed**: use-after-drop and use-after-consumption return E0402.
- **F10 partially fixed**: Fn/FnMut/FnOnce subset direction is correct, but capturing closure Copy/drop state is wrong (finding 1).
- **F11 fixed**: orphan checks strip references to the outermost nominal type.
- **F12 fixed**: checks are not passing when binaries are missing; both unit binaries are executed and counts recorded.
- **F13 partially fixed**: duplicate captures produce E0408, but still create duplicate state/drop events (finding 6).

## Findings

### M7R2-1 — CRITICAL: capturing closures are reported `Copy` and non-dropping

**Files:** `src/sema/generics.cpp:795-796` (`case Type::Kind::Closure: return true;`), `src/sema/generics.cpp:826-827` (`case Type::Kind::Closure: return false;`), `include/langc/analysis/closure.h:82-91` (`type()` returns only `Type::closure(capability)`; capture state is discarded).

**Spec/boundary:** `01_LANGUAGE_SPEC.md:286` — “capturing closures … are never `Copy`”; non-capturing closures are `Copy`; `SCOPE.md` §12 requires validated Copy/Drop at the engine boundary.

**Evidence:** probe A: a capturing `Fn` closure with a non-Copy, needs-drop capture reports `capability=0 isCopy=1 needsDrop=0`; after `MoveOut`, `capability=2 isCopy=1 needsDrop=0`. No test asserts `isCopy`/`needsDrop` for a capturing closure.

**Correction:** carry capture presence and aggregate needs-drop on the closure `Type` (or a `copy`/`needs_drop` flag); `ClosureChecker::type()` must populate it from `report_`; `isCopy(Closure)` is false whenever captures exist; `needsDrop(Closure)` is true when any capture needs drop. Keep non-capturing `Fn` Copy.

**Acceptance:** capturing `Fn`/`FnMut`/`FnOnce` with a droppy capture → `isCopy == false`, `needsDrop == true`; non-capturing `Fn` → Copy; mutating `isCopy(Closure)` to `true` must fail a test.

### M7R2-2 — MAJOR: method lookup does not substitute impl type parameters

**Files:** `src/sema/generics.cpp:30-32` (`unify` returns true for any `Parameter`), `src/sema/generics.cpp:575-578` (inherent argument match), `src/sema/generics.cpp:643-647` (trait argument match), `src/sema/generics.cpp:437-467` (only `Self` is substituted into expected signatures).

**Spec/boundary:** `01_LANGUAGE_SPEC.md:284` — implementation methods must match “after substituting `Self` and impl type parameters”; method resolution must satisfy receiver and argument types; `SCOPE.md` §12.

**Evidence:** probe B: `impl<T> ... fn f(self, x: T)` on `S<T>`; `resolveMethod(S<i32>, "f", {bool})` returns `found=1 ambiguous=0`. Because `T` remains a wildcard, a `bool` argument is accepted where `i32` is required. No test covers impl-parameter substitution.

**Correction:** unify `impl.self_type` with the receiver to bind impl type parameters, substitute them into method parameters/results before matching, and reject calls with unresolved parameters. Apply the same substitution in inherent, trait, and associated resolution and in the returned signature.

**Acceptance:** the probe returns `found=0`; `S<i32>` with `i32` is found; a generic method with a method-level parameter still works.

### M7R2-3 — MAJOR: `Self` in method signatures is rejected and treated as a wildcard

**Files:** `src/sema/generics.cpp:88-93` (`validType` rejects `Self` as an unknown generic parameter), `src/sema/generics.cpp:331` (trait method validation), `src/sema/generics.cpp:448` (impl method validation), `src/sema/generics.cpp:457-467` (only expected side substituted), `src/sema/generics.cpp:139-143` (exact signature compare).

**Spec/boundary:** `01_LANGUAGE_SPEC.md:199` — “`Self` is a type only inside trait/inherent method declarations and implementations”; `01_LANGUAGE_SPEC.md:284` — substitute `Self`.

**Evidence:** probe 5: a trait method and matching impl method `fn f(&self) -> Self` produce three diagnostics: two `E0302 unknown generic parameter 'Self'` (trait and impl validation) and `E0304 method 'f' does not match the trait signature`. A legal `Self` return is rejected.

**Correction:** allow `Self` in method-signature type validation; resolve it to `impl.self_type` on both the trait-expected and impl-provided sides before validation and comparison; do not treat `Self` as a wildcard during lookup.

**Acceptance:** `fn f(&self) -> Self` is accepted; `-> bool` is rejected with E0304; a `Self` parameter does not accept an unrelated argument type.

### M7R2-4 — MAJOR: legal generic `Drop` impl is rejected

**File:** `src/sema/generics.cpp:395-398` — `shape_ok` requires `impl.type_parameters.empty()` and `impl.self_type.arguments.empty()`.

**Spec/boundary:** `01_LANGUAGE_SPEC.md:287` — “These rules also apply to generic nominal types after monomorphization”; `01_LANGUAGE_SPEC.md:200` — impl blocks accept type parameters; `SCOPE.md` §12 validated Drop.

**Evidence:** probe C: `impl<T> Drop for Foo<T> { fn drop(&mut self) {} }` with local generic `Foo<T>` reports `E0304 Drop must be implemented for a local nominal type with 'fn drop(&mut self)'` and `E0304 type 'Foo' declares a destructor without a valid Drop impl`. Tests cover only non-generic `Drop`.

**Correction:** permit impl type parameters and generic self arguments; substitute them per concrete type; record the resulting concrete type in `drop_types`; validate that the concrete type is local and nominal and that the method is exactly `drop(&mut self)`.

**Acceptance:** probe C produces no diagnostics; duplicate, foreign, extra-method, and malformed `Drop` impls still produce E0304.

### M7R2-5 — MAJOR: trait type arguments are unrepresentable and ignored

**Files:** `include/langc/sema/generics.h:75-82` — `TraitImpl` has no trait type-argument field; `src/sema/generics.cpp:437-467` — expected trait methods are not substituted with trait arguments; `src/sema/generics.cpp:483-484` — overlap checks only trait name + self type; `src/sema/generics.cpp:557-560` — `implementsTrait` ignores trait arguments.

**Spec/boundary:** `01_LANGUAGE_SPEC.md:200` — traits accept type parameters; `01_LANGUAGE_SPEC.md:284` — impl methods must match after substitution; `SCOPE.md` §12 generic templates and coherence.

**Evidence:** probe 3: `TraitDecl Tr` with `T` and `fn f(&self, x: T)`, `TraitImpl Tr for S` with `fn f(&self, x: i32)` produces `E0304 method 'f' does not match the trait signature`; `implementsTrait(S, Tr)` returns 1, ignoring the missing/incorrect trait arguments. `TraitImpl` cannot express `impl Tr<i32> for S`.

**Correction:** represent a trait reference with trait arguments (or equivalent), validate arity, substitute trait arguments into expected method signatures, and include them in overlap and `implementsTrait` comparisons. `impl Tr<i32> for S` and `impl Tr<bool> for S` must be distinguishable and non-overlapping.

**Acceptance:** `impl Tr<i32> for S` is accepted, `Tr<bool>` is a separate impl, wrong arity/wrong arg is E0304, and generic trait bounds work.

### M7R2-6 — MINOR: duplicate captures leave duplicate state and drop events

**Files:** `src/analysis/closure.cpp:23-26` diagnoses a duplicate name but still pushes a capture state; `src/analysis/closure.cpp:169-175` iterates every duplicate in `dropResidual()`.

**Spec/boundary:** `01_LANGUAGE_SPEC.md` §13 per-capture state; `02_OWNERSHIP_AND_BORROW_CHECKER.md` §4.3; F13 acceptance.

**Evidence:** probe E: two captures named `a` → `states=2 diagnostics=1 drops=2`. `testDuplicateCaptureRejected` asserts only the E0408 diagnostic.

**Correction:** reject the duplicate without creating a second state, or deduplicate state/drop events by capture name. One capture must produce one state and one drop event.

**Acceptance:** duplicate capture → one E0408, `states=1`, `drops=1`.

### M7R2-7 — MINOR: `implementsTrait("Drop")` accepts a malformed impl

**File:** `src/sema/generics.cpp:531-534` — any impl with `trait_name == "Drop"` and exactly matching `self_type` returns true; the shape predicate exists only in `check()` at `src/sema/generics.cpp:395-398`.

**Spec/boundary:** `01_LANGUAGE_SPEC.md:287`; F5 required a “validated Drop impl.”

**Evidence:** probe G: an impl with `drop(&mut self)` plus an extra method produces `check E0304=1` but `implementsTrait=1`. A caller using `implementsTrait` without `check` can accept an invalid Drop bound.

**Correction:** use one shared “valid Drop impl” predicate in both `check()` and `implementsTrait`; the bound is satisfied only by a valid local nominal Drop impl.

**Acceptance:** malformed/foreign/duplicate Drop impls return false for the Drop bound.

### M7R2-8 — MINOR: test coverage gaps allow semantic mutations to survive

**Files:** `tests/unit/generics_test.cpp:358-425`; `tests/unit/closure_test.cpp:216`; `include/langc/sema/generics.h:146`; `src/sema/generics.cpp:703`.

**Spec/boundary:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:153`; F3 acceptance; `01_LANGUAGE_SPEC.md:286`.

**Evidence:** `/tmp/agents/m7review/evidence/mutations.txt`:
- `depth >=` → `>`: all 16 generics tests still pass; 65-chain probe then reports `diags=0` (should be E0703).
- default `max_code_size = 8192` → `999999`: all 16 tests still pass.
- reverse-order drop loop mutation is caught at `tests/unit/closure_test.cpp:141`; instance-budget clearing is caught at `tests/unit/generics_test.cpp:404`.
- no test asserts capturing-closure `isCopy`/`needsDrop`; no generic `Drop` or generic trait test.

**Correction:** add exact depth 64 accepted/65 rejected, default code size 8,192 accepted/8,193 rejected, capturing-closure Copy/drop, generic Drop, and generic trait tests.

**Acceptance:** each listed mutation causes at least one test failure.

### M7R2-9 — MINOR: malformed `Type` can crash diagnostics instead of producing E0302

**Files:** `src/sema/generics.cpp:257` (`typeName` calls `arguments.at(0)` for `Reference`), `src/sema/generics.cpp:96` (`validType` same), `src/sema/generics.cpp:52/55` (`unify` same); `Type::arguments` is public, so `Kind::Reference`/`Kind::Array` with no arguments is constructible.

**Spec/boundary:** Engine boundary robustness; a malformed typed model should produce a diagnostic, not terminate.

**Evidence:** probe 4: `typeName` throws `vector::_M_range_check: __n (which is 0) >= this->size() (which is 0)` for a `Reference` with empty arguments; `isCopy` returns 1 and `needsDrop` 0.

**Correction:** guard empty argument lists in `typeName`, `validType`, `unify`, `isCopy`, and `needsDrop`, or enforce via constructors/factories; emit E0302 for malformed types.

**Acceptance:** all probes return diagnostics without throwing.

### M7R2-10 — MINOR: report/traceability claims overstate validated semantics

**Files:** `reports/m7/M7_IMPLEMENTATION.md:30-31` (“validated local Drop impl”), `:37` (“structural Copy”), `:42-43`; `reports/m7/TRACEABILITY.md:11,14-15`; `reports/m7/FIXES_ROUND_1.md:18`.

**Spec/boundary:** `SCOPE.md` §12 — no source-level completeness claim, but engine claims must be accurate.

**Evidence:** findings 1, 3, 4, 5 contradict “validated Drop”, “structural Copy”, and complete generic-template/trait-signature claims. The implementation does defer source-frontend work honestly; the engine-level claims are the problem.

**Correction:** fix the code, then update the claims to match the tested engine behavior; keep the source-frontend deferral explicit.

**Acceptance:** every claim in the implementation/traceability report maps to a passing test, with deferred source-level items clearly marked.

## Conclusion

The diff is identifiable, the independent build matrix is clean, and most round-1 fixes are real. However, the engine still accepts an unsound Copy/drop model for capturing closures and rejects or mis-resolves legal generic/`Self`/generic-`Drop`/generic-trait constructs. These are ordinary in-scope defects at the approved typed-model boundary, not owner decisions, so the verdict is **NEEDS_CHANGES**, not `OWNER_BLOCKER`.

Skipped: no source-level parser/lowering review, per the approved M7 boundary; no repository modifications were made.
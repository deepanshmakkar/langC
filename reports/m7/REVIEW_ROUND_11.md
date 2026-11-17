MILESTONE: M7
VERDICT: **NEEDS_CHANGES**
CRITICAL: 0  MAJOR: 0  MINOR: 1
FINDINGS: M7R11-1 `tests/unit/generics_test.cpp:1133-1135`
EVIDENCE: `reports/m7/M7.diff` sha256 `4cbfc4dca6c1134c2c26a2eedab0f0455296bc5c0979cab998f5f0250e0d8e1e`; staged hash `a3b10ff157ea9d4cad210d175b93c393d89a5f2594a93bfcc1893692fbf0bd87`; archived 74/74 checks, 9×18/18 ctest, 21 generics/24 closure; direct probes below.

## Identity and evidence — verified

- HEAD `b8f431a`; M6 accepted code `2511b8d07d5e`. Staged tree: 111 entries. `M7.diff` has 110; the only difference is the added `reports/m7/diff.sha256` self-hash entry, the same metadata pattern used in prior rounds. `git diff --cached --check` rc=0. No unstaged/untracked files; no worktree drift. No M8 files.
- `/tmp` and the repo are read-only, so probes were built in `/dev/shm`; no repository files were modified.
- Archived evidence is current relative to the fix: `src/sema/generics.cpp` mtime 17:56, `checks.tsv`/logs 18:21; `checks.tsv` 74/74 PASS; `test_counts.tsv` 9 configurations × 18/18; logs report 21 generics and 24 closure tests in every configuration. Direct `build/debug` and `build/asan` binaries pass 21/24 rc=0. A direct `ctest` fails only because the read-only repo cannot create `Testing/Temporary/LastTest.log`; that is not a test failure. Full 9-config gate intentionally not rerun per instruction.

## Finding

### M7R11-1 MINOR — `user_drop` regression test is non-discriminating; exact trio’s `E0304=1` case is not actually asserted

**File:line:** `tests/unit/generics_test.cpp:1133-1135` (`drop_copy_bound`), with `src/sema/generics.cpp:859-862` (independent missing-`Drop` diagnostic) and `src/sema/generics.cpp:704-706` (structural `user_drop` rejection).

**Spec:** `SCOPE.md` §12 (“validated Copy/Drop treatment”, “per-parameter bounds”); round-10 acceptance requires the three Copy cases to yield `0/1/1` E0304.

**Evidence:** `drop_copy_bound` sets `user_drop = true` but supplies no valid `Drop` impl. `check()` therefore emits two `E0304`s: the intended structural Copy rejection, plus `type S declares a destructor without a valid Drop impl` at `src/sema/generics.cpp:859-862`. `assert(hasCode(..., "E0304"))` passes even if `structurally_copy` wrongly accepts a user-Drop type, because the unrelated missing-`Drop` diagnostic still exists. With a valid `Drop` impl, the exact trio is correct:

```text
clean T:Copy, trait arg S<T>        E0304=0
no T:Copy                           E0304=1
S user_drop, bare marker            E0304=2   (Copy + independent missing-Drop)
S user_drop, valid Drop impl        E0304=1
```

The implementation is functionally correct; the committed test does not prove the `user_drop` branch.

**Correction:** Make the fixture a valid user-Drop program by declaring the builtin `Drop` trait and adding a valid `impl Drop for S<T>` with `drop(&mut self) -> Unit`, then assert exactly one `E0304` (or the Copy-specific diagnostic). Optionally add enum/array/nested cases in the same regression block; external probes confirm those branches work.

**Acceptance:** exact trio yields `0/1/1`; the test fails if the structural `user_drop` rejection is removed or changed to accept; existing 21 generics/24 closure tests and 18 ctest targets stay green.

## Rechecks — no functional failures found

- **M7R10-1 exact trio:** clean `impl<T: Copy> Tr<S<T>> for S<T>` `E0304=0`; no `T: Copy` `E0304=1`; `S` user-Drop with a valid `Drop` impl `E0304=1`. Nested `W<T>` under `T: Copy` = 0/no-bound = 1; `[T; 3]` field = 0; `[&mut T; 3]` = 1; enum `E<T>` = 0, user-Drop enum = 1; `Vec<T>` field = 1; `String` trait arg = 1; embedded user-Drop nominal `C<T>` = 1; mutable-ref trait arg = 1. No false acceptance of user Drop, `Vec`, `String`, or mutable references found.
- **M7R10-2:** no `expected_substitutions.erase` loop remains; `FIXES_ROUND_9.md`/`FIXES_ROUND_10.md` and the code now agree. No dead-loop finding.
- **R9-1:** trait decl, inherent, and trait-impl duplicate `f<T,T>` each `E0202=1`; single `f<T>` `E0202=0`, `E0304=0`.
- **R9-2:** reversed same-parameter bounds clean; missing, distinct extra, wrong-position, extra bound-list, and no-bound cases each `E0304=1`.
- **R8-1/R8-2:** `f<T> -> T` shadow `E0304=1`; `f<N> -> outer T` clean; `f<N> -> N` `E0304=1`; `resolveMethod(S<i32>, "g", {bool})` found with `bool` result for both `T` and `N` spellings.
- **R7:** `implementsTrait(S<i32>, "Concrete", {i32})` true; `S<bool>` false; wrong trait argument false.
- **ASan/UBSan:** clean/no-bound probe `E0304=0/1`, no sanitizer report. Direct ASan binaries pass both test suites.
- **No source-completeness claim:** `SCOPE.md` §12, `reports/m7/TRACEABILITY.md` lines 23-35, and `reports/m7/M7_IMPLEMENTATION.md` explicitly defer source parsing/typechecking. No M8 work.

## Residual observation — non-blocking

Generic-receiver method resolution remains a known limitation: `resolveMethod(Type::nominal("S", {parameter("T")}), ...)` returns `found=0` for the same `Copy`-bounded trait argument, while concrete `S<i32>` resolves correctly. `allParametersBound` at `src/sema/generics.cpp:303-310` requires all impl parameters to be concrete. This is unchanged from rounds 9–10, is not introduced by M7R10-1, and is outside the round-10 fix acceptance (which uses `check()` and concrete lookup). It should be documented in `TRACEABILITY.md` as a concrete-receiver-only API limitation, but I did not count it as a blocker for this round.

No files were modified. Skip: full 9-config gate and source-frontend paths, per instruction and approved M7 boundary. Risk: the only blocking issue is test evidence, not the structural Copy implementation.
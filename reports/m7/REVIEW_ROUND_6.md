I'll start by verifying the diff identity and reading the round-5 context.VERDICT: NEEDS_CHANGES

MILESTONE: M7 (round 5)
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: M7R6-1, M7R6-2
EVIDENCE: `reports/m7/checks.tsv`, `reports/m7/test_counts.tsv`, `reports/m7/logs/ctest-gcc-debug.log`, `reports/m7/M7.diff`, direct probes below

## Identity / evidence caveat

- `reports/m7/M7.diff` sha256 = `4c6e8a57c2d79354f050c5881ad247b77657fe7303a64c03ee8aa0ac036f30a8` — matches.
- Staged tree excluding `reports/m7/diff.sha256` hashes to the same value; 101 staged paths; `git diff --cached --check` rc0.
- **Worktree changed during review** at `2026-11-16 15:08:08`: `AM src/sema/generics.cpp`, `AM tests/unit/generics_test.cpp`. The index still matches `M7.diff`, so this review is against the **staged blob**, not the worktree. The worktree contains an unstaged candidate fix at `src/sema/generics.cpp:721/723` (`substitutions` → `self_substitutions`) plus a 24-line test; neither is credited here.
- Archived binaries/logs (built 11:22, logs 11:36) correspond to the staged tree. Direct binaries: 21 generics / 24 closure. Probe: 30/30, `failures=0`. `ctest` rerun was attempted but the repo is read-only (`Cannot open ... LastTest.log.tmp: Read-only file system`); archived ctest log shows 18/18 and `test_counts.tsv` shows 9 configs × 18/18. I am not claiming a fresh ctest run.

## M7R6-1 — MAJOR — same-name trait/impl parameter collision still in `check()`

**File:** `src/sema/generics.cpp:717-722` (staged blob)
**Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:284` — impl method must match “after substituting `Self` and impl type parameters”; it must not substitute the impl’s own parameters using the trait’s arguments.

`check()` builds `substitutions` from trait parameter names at `:685-686`, then applies it to **both** the expected trait method (`:712-716`) and the **provided impl method** (`:717-722`). If an impl parameter has the same name as a trait parameter, the trait argument overwrites the impl parameter and hides a signature mismatch.

**Evidence** (rebuilt against staged sources; minimal program):

```cpp
// trait
TraitDecl Tr<U>; method f(x: U) -> U;
// impl: U is the impl's own parameter, determined by S<U>; Tr<i32> expects f(i32)->i32
TraitImpl impl<U> Tr<i32> for S<U>; method f(x: U) -> U;
```

Observed:

```text
impl<U> Tr<i32> for S<U>, method f(U)->U (same name) E0304=0 total=0
resolve S<bool> f(bool) found=1 sig=bool->bool; f(i32) found=0
control impl<T> Tr<i32> for S<T>, method f(T)->T (different name) E0304=1
  E0304 method `f` does not match the trait signature
control same name f(i32)->i32 E0304=0
```

The different-name control proves the bug is the name collision, not merely the impl method using an impl parameter. The round-5 fixture (`tests/unit/generics_test.cpp:821-852`) uses trait argument `T` (identity substitution), so it cannot expose this; the bug appears when the trait argument is concrete and the impl parameter reuses the trait parameter name. This is the same root cause as M7R5-1, left in `check()` while only `resolveMethod` prebinding was removed.

**Correction:** Do not apply trait-parameter substitutions to the provided impl method. Compare the method as declared (optionally substituting only `Self`) against the expected method after trait-argument substitution; or keep trait/impl namespaces separate. The unstaged worktree edit (`self_substitutions` at `:721/723`) is the right shape and passes the probe, but must be staged and reviewed.

**Acceptance:** the exact probe above emits `E0304` for `f(U)` and is clean for `f(i32)`; the existing `impl<T: Display> Tr<T> for S` fixture remains `E0304`-free with `implementsTrait` i32 true/bool false and `resolveMethod` i32 param/result i32, bool false; re-hash the staged tree.

## M7R6-2 — MINOR — alpha-negative regression missing

**File:** `tests/unit/generics_test.cpp:854-878` (staged)
**Spec:** `01_LANGUAGE_SPEC.md:284`; M7R5-2 acceptance.

Only the positive alpha-renamed case is asserted (`:878`). Different arity/bound/result are not encoded, although direct probing shows `E0304=1` for all three. The fix changed `sameSignature` broadly; without these cases the behavior is unprotected.

**Correction:** add alpha-diff-arity, alpha-diff-bound and alpha-diff-result cases in the alpha block.

**Acceptance:** alpha-renamed yields no `E0304`; each differing arity/bound/result yields `E0304`.

## Round-5 checks

- **M7R5-1 required fixture:** passes — no `E0304`; `implementsTrait` i32 true / bool false; `resolveMethod` i32 found with i32 param/result; bool false.
- **M7R5-2:** alpha-renamed accepted; different arity/bound/result all `E0304=1` — behavior passes, test gap is M7R6-2.
- **M7R5-3:** `Tr<Wrapper<T>>` accepted with generic `Display` impl; without `Display` impl `E0304`; the stronger unprovable-bound branch (candidate requires `T: Display`, enclosing `T` unbounded) also rejects with `E0304`. No staged regression test for that branch.
- **M7R4-1..9:** probe 30/30 pass.
- **Counts:** 21 generics / 24 closure; all test definitions are called; no skip/TODO markers. `M7_IMPLEMENTATION.md:9-17` and `TRACEABILITY.md:23-34` explicitly defer source parsing/typechecking of generics/traits/closures; no source-completeness claim found. Gate logs claim no more than verified behavior.

**Non-blocking note:** on an already-invalid program (impl method names a non-impl trait parameter, so `validSignature` emits `E0302`), `resolveMethod` can return a bool→bool match. Valid typed-model inputs cannot reach it; not counted as a finding.

No owner decision is required; M7R6-1 is an ordinary MAJOR defect. No files were modified during this review.
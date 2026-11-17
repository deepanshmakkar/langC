I'll start by verifying the diff identity and repository state.MILESTONE: M7
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 2  MINOR: 1
FINDINGS: M7R8-1, M7R8-2, M7R8-3
EVIDENCE: reports/m7/checks.tsv; reports/m7/test_counts.tsv; build/{debug,release,asan,ubsan,asan-ubsan}/langc_{generics,closure}_tests; /tmp/agents/m7r8/probe{1,2,3,4,5,6,7,8}.cpp and logs

## Identity and evidence

- HEAD `b8f431a`; 105 staged files (102 A, 3 M), 0 unstaged, 0 untracked; no worktree drift.
- `reports/m7/M7.diff` sha256 is `385eb76b5bb5812f501d200de5bdc634d56df3990271d2b2c6dec652ede0effe`.
- `git diff --cached --binary` hashes to `f99a08518f...`; excluding only `reports/m7/diff.sha256` (the self-hash metadata file) gives exactly `385eb76b...`. This is expected, not drift.
- Archived evidence: `checks.tsv` has 74/74 PASS; `test_counts.tsv` has 9 configurations × 18/18 tests.
- Direct binaries: all five build configs report `21 tests passed` for generics and `24 tests passed` for closures, rc=0.
- No full 9-config gate rerun, per instruction. Targeted probes were compiled against the current `build/debug/liblangc_sema.a` or ASan/UBSan libraries. No files were modified.

## Rechecks

- **M7R7-1: PASS.** `impl<U: Display> Tr<i32> for S<U>` gives `E0304=0`, `implementsTrait(S<bool>) == false`, `implementsTrait(S<i32>) == true`. Inverse `Tr<bool>` gives `E0304=0`, `S<i32> == true`, `S<bool> == false`. Probe2: 7/7 assertions passed.
- **M7R7-2 narrow check: PASS.** Trait `Shadow<T> { fn f<T>(T)->T }`; same-name impl method and alpha-renamed impl method both give `E0304=0`.
- M7R6-1/2 and M7R4/R5 regressions pass through the existing 21 generics tests and direct binaries; no dead tests found (21/21 and 24/24 definitions called).
- No source-completeness overclaim: `reports/m7/M7_IMPLEMENTATION.md:9-17` and `reports/m7/TRACEABILITY.md:23-34` explicitly defer source generics/traits/closures.
- ASan/UBSan probes showed no sanitizer reports.

## M7R8-1 — MAJOR: method generic vs impl parameter name collision in `check()`

**Location:** `src/sema/generics.cpp:205-223` (`sameSignature`), `src/sema/generics.cpp:708-733` (trait method comparison)
**Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:284` — impl method must match after substituting Self and impl type parameters, preserving generic parameter/bound structure.

`sameSignature` alpha-renames the expected method’s type parameters by bare string name:

```cpp
Substitutions renamed;
for (std::size_t i = 0; i < left.type_parameters.size(); ++i) {
    renamed[right.type_parameters[i]] = Type::parameter(left.type_parameters[i]);
}
```

If the trait method’s generic parameter has the same spelling as an impl type parameter, that rename also rewrites the outer impl parameter.

Trait:

```cpp
trait Tr<U> { fn f<T>(x:T) -> U; }
```

Impl:

```cpp
impl<T> Tr<T> for S<T>
```

Probe4 (`/tmp/agents/m7r8/probe4.cpp`) produced:

| Provided method | Expected | Actual |
|---|---|---|
| `f<T>(x:T)->T` | E0304=1 (result is method T, expected outer impl T) | **E0304=0** |
| `f<N>(x:N)->T` | E0304=0 (distinct method generic, result outer T) | **E0304=1** |
| `f<N>(x:N)->N` | E0304=1 (wrong result) | **E0304=0** |

The no-shadow alpha pair is decisive: `f<N>(x:N)->T` should be accepted and `f<N>(x:N)->N` should be rejected. The engine does the opposite because expected `U -> impl T` and expected method generic `T` both become `T`, then `sameSignature` renames both to `N`.

Probe8 confirms the boundary: with trait method generic `T` and impl outer `M`, `M/N/M => E0304=0` and `M/N/N => E0304=1`; changing outer `M` to `T` flips both (`T/N/T => 1`, `T/N/N => 0`).

**Test gap:** `tests/unit/generics_test.cpp:895-927` covers only trait-parameter shadowing (`Shadow<T>`, impl param `U`, method `U`/alpha `N`). It does not cover a trait method generic colliding with an impl parameter.

**Correction:** Do not erase or rename parameters by raw string. Give method generics a distinct scope/identity, or freshen/alpha-rename method generic names first in both expected and provided signatures before applying `expected_substitutions` and before `sameSignature`. Then compare outer impl parameters separately. Preserve the valid shadowing case in check #4.

**Acceptance:**
- `impl<T> Tr<T> for S<T>` with trait `Tr<U> { fn f<T>(x:T)->U }`:
  - `fn f<T>(x:T)->T` => E0304=1
  - `fn f<N>(x:N)->T` => E0304=0
  - `fn f<N>(x:N)->N` => E0304=1
- Existing check #4 (`trait Tr<T> { fn f<T>(T)->T }`, same and alpha impl) remains E0304=0 for both.
- Add the probe4/probe8 cases as regressions.

## M7R8-2 — MAJOR: shared substitution map leaks method generics in method resolution

**Location:** `src/sema/generics.cpp:897-915` (`resolveMethod` matcher), `:947-977` (trait path), `:999-1028` (`resolveAssociated`)
**Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:285` — exactly one trait impl satisfying receiver/arguments; method resolution must be independent of spelling.

The matcher substitutes the method parameter with the impl/self bindings before matching:

```cpp
if (!matchType(substitute(method.parameters[i], bindings), arguments[i], bindings)) {
```

`bindings` already contains the impl parameter `T -> i32`, so the method’s own generic `T` is rewritten to `i32` before the call argument (`bool`) is matched.

Probe3/5/7 results:

| Program | Same-name | Alpha-renamed |
|---|---|---|
| `trait Tr<U> { fn g<T>(T)->T }`, `impl<T> Tr<T> for S<T>`, method `g<T>` vs `g<N>`; `S<i32>.g(bool)` | `found=0` | `found=1`, result `bool` |
| R7 shadow: `trait Shadow<T> { fn f<T>(T)->T }`, `impl<T> Shadow<T> for S`, method `f<T>` vs `f<N>`; `S.f(i32)` | `found=1`, result `i32` | `found=0` |
| Inherent `impl<T> S<T> { fn new<T>(x:T)->S<T> }`; `S::<i32>::new(bool)` | `found=0` | `found=1`, result `S<bool>` |
| Inherent `impl<T> S<T> { fn g<T>(x:T)->T }`; `S<i32>.g(bool)` | `found=0` | `found=1`, result `bool` |

The first, third, and fourth cases have a valid, unshadowed impl parameter fixed by the receiver; the method generic should bind to `bool`. The R7 shadow case is also name-dependent: same-name resolves by accident while the alpha form does not.

**Correction:** Use a per-candidate method binding map. Copy self/impl bindings for receiver and impl parameters, but do not use them to substitute method generic names; match method parameters into a separate map, then merge only method bindings for result substitution. Apply the same isolation to `resolveMethod` inherent/trait paths and `resolveAssociated`.

**Acceptance:**
- `S<i32>.g(bool)` for both same-name and alpha methods: `found=true`, result `bool`.
- Inherent associated `S::<i32>::new(bool)` for both: `found=true`, result `S<bool>`.
- R7 shadow same/alpha: identical resolution behavior; no spelling-dependent found/result.
- Check #4 remains E0304=0 for both.

## M7R8-3 — MINOR: duplicate method generic names accepted

**Location:** `src/sema/generics.cpp:192-203` (`validSignature`)
**Spec:** `01_LANGUAGE_SPEC.md:284` generic parameter/bound structure; consistency with duplicate declaration E0202 at `src/sema/generics.cpp:671-675`.

`validSignature` inserts method type parameters into a `std::set` without comparing sizes:

```cpp
std::set<std::string> parameters = outer_parameters;
parameters.insert(method.type_parameters.begin(), method.type_parameters.end());
```

Probe6: trait and impl method `fn f<T,T>(x:T)->T` produce **0 diagnostics**. A duplicate function/trait/impl declaration elsewhere is E0202.

**Correction:** If `std::set<std::string>(method.type_parameters.begin(), method.type_parameters.end()).size() != method.type_parameters.size()`, emit an E0202-style diagnostic at the method.

**Acceptance:** `fn f<T,T>` is diagnosed; `fn f<T>` remains accepted; add trait, inherent, and impl method regressions.

## Conclusion

The round-7 fixes are present and the exact M7R7-1/M7R7-2 check cases pass, but the underlying flat-name binding model still leaks in `check()` and in all three method-resolution paths. M7R8-1 and M7R8-2 are actionable MAJOR defects; M7R8-3 is a MINOR validity gap. No scope/semantic change or owner decision is required, so this is **NEEDS_CHANGES**, not `OWNER_BLOCKER`.

Review was read-only; no repository files were written. Probes and logs are under `/tmp/agents/m7r8/`.
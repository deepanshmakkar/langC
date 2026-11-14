I'll start by reading the review request and supporting documents.MILESTONE: BRIDGE-R6 (post-MVP bridge)
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 3  MINOR: 1

**F1 — MAJOR — a shared/diamond module is loaded twice, producing a false E0202**
- `src/frontend/package.cpp:103`, `:191` check `completed`, but nothing ever inserts into it; `load()` at `:221` re-reads any module already loaded, and `:170` pushes a second `Loaded`. `finish()` then sees duplicate declarations at `:583-599`.
- Spec: `01_LANGUAGE_SPEC.md:481` (one deterministic package module graph), `:490` (duplicate function is within one module; here there is still only one declaration).
- Evidence: staged Debug `langc check` on `common` imported by both `mods::a` and `mods::b` returned rc 1 with exactly `main.lang:2:10: error[E0202]: duplicate function 4_mods6_common__c`. No 46-check fixture covers this diamond. This is a valid program rejected.
- Correction: after the `visiting` cycle test, return the cached module when it is completed; populate `completed` after successful loading (and `failed_identities_` on failure); remove the dead `:106` condition; add a diamond fixture.
- Acceptance: diamond check/run succeeds (return 2), each module loaded once, no E0202; linear/nested imports unchanged.

**F2 — MAJOR — blanket `crate` skip hides real cycles and silently drops unresolved `crate` imports**
- `src/frontend/package.cpp:188-190` does `if (prefix_key == "crate") continue;`, bypassing the cycle check at `:194` for every module. `loadPackage` erases `crate` at `:735`, and `finish` silently skips missing modules at `:612-614`.
- Spec: `01_LANGUAGE_SPEC.md:481` (“import cycles are errors”), `:486` (unresolved module is E0204; missing item is E0201).
- Evidence: root with no header, child `use crate::helper;`, root `pub fn helper` → `check` rc 0, `run` rc 10, no E0204: an illegal root→child→root cycle is accepted. Conversely `module app; use app::helper;` gets one E0204 (false self-cycle), while the contract’s root `use crate::helper` is accepted. By inspection, declared-root `use crate::missing;` is skipped entirely and accepted when unused, instead of E0204.
- Correction: key self-import on the current module identity (`key`/`module_path`), not the literal `crate`; otherwise check `visiting` as a cycle. Do not blanket-skip `crate`; when the root declares another identity, `crate` must resolve as a real module or E0204. Do not silently `continue` at `:612` for a non-bundled, non-failed missing module.
- Acceptance: child→implicit-root cycle gives exactly one E0204; declared-root `use crate::x` gives E0204; root `use crate::helper` still succeeds; declared-root self-import no longer false-cycles.

**F3 — MAJOR — a `let` initializer is treated as inside its own binding’s scope**
- `src/frontend/package.cpp:307-310` sets `declared = statement.span.byte_start`; `isLocal` at `:331-340` accepts any use with `use.byte_start >= declared`, including the initializer. The bridge therefore does not rewrite an imported call/const in the initializer; sema (`analyzer.cpp:510-536` binds the local only after analyzing the initializer) reports E0201.
- Spec: `01_LANGUAGE_SPEC.md:488` (local/parameter shadowing; a local is not in scope before its declaration completes).
- Evidence: `use mods::shadow::f as g; ... let g: i32 = g();` → `E0201 unknown function 'g'` (expected 5). Same for imported `X` with `let X: i32 = X + 1;` → `E0201 unknown name 'X'` (expected 11). The nested-block contract fixtures still pass 46/46.
- Correction: set `declared` to the end of the initializer expression (or the declared name’s end when there is no initializer), not the statement start; retain the block span for `scope_start/scope_end`.
- Acceptance: both initializer-shadow fixtures compile/run with the outer binding; nested shadow and imported-call contract checks unchanged.

**F4 — MINOR — declared-root `main` is not mangled, but its item target is**
- `src/frontend/package.cpp:602` gives every function the mangled target; `:690-692` skips mangling `main` only for module index 0.
- Spec: `01_LANGUAGE_SPEC.md:488` (same-module declarations resolve), `:477` (declared root identity).
- Evidence: `module app; fn a() -> i32 { return main(); } fn main() -> i32 { return 0; }` → `E0201 unknown function '3_app__main'`; the same fixture with `module crate;` returns 0.
- Correction: use `"main"` as the item target for the root’s `main` (matching the skipped mangling), or mangle both consistently and update entry lookup.
- Acceptance: declared-root same-module `main()` call compiles; crate-root behavior unchanged; an imported public root `main` resolves.

**Round-5 verification**
- Lexical nested shadow and shadowed-local-then-imported-call: 46/46 contract checks pass. The initializer edge is F3.
- Root declared identity/cycle: app cycle produced exactly one `E0204` at `mods/child_cycle.lang:2:1`; root outside `--module-root` ran correctly (rc 6). Implicit-root cycle is F2.
- Private const: JSON `E0203`, file `mods/sneaky2.lang`, bytes 65–84, start 3:21, end 3:40; human `sneaky2.lang:3:21`. Correct in both outputs.
- 61-check accounting: `checks.tsv` has 61 data rows (60 expected rc 0, one rc 2 unknown-command); `run_checks.sh` has 34 explicit `run` calls + 27 loop invocations = 61. Ledger `:121-122` is historical 62/40; `:123` records the current 61/46. Full gate not re-executed here (needs writable in-tree/sanitizer builds); accounting is internally consistent.

**Diff/build evidence**
- `reports/bridge/Bridge.diff` sha256 `82dfd33cd8b3aaa231cd8e65be4b1f1046c972e9b2f3503a064f978652d540e2` matches `reports/bridge/diff.sha256`; staged diff excluding `diff.sha256` is byte-identical to `Bridge.diff`; no `Bridge.diff`/`diff.sha256` sections; `git diff --cached --check` rc 0. `diff.sha256` is staged; `Bridge.diff` is untracked/excluded.
- Exact reverse-apply: `git apply -R` rc 0; `diff -r` base vs post shows only the residual excluded `reports/bridge/diff.sha256`; base 397 files, post 398, index 477.
- Debug build: cmake/ninja rc 0, 44 targets. Fresh-directory bridge contract: rc 0, 46 checks, 0 failures.
- CTest on the staged tree: 12/15, not 15/15. `langc_bridge_contract` passes; `langc_m4_e2e`/`langc_m4_differential` fail because `tests/m4/*.sh` write `$source_root/.tmp` (read-only in this review environment); `langc_version_contract` fails only because the out-of-tree build CWD is not a git worktree, and passes when run from a git worktree. These are environment/harness limitations, not bridge regressions.

Skipped: full 61-check gate (requires writable in-tree and sanitizer builds) and the m4/version checks were not independently reproduced end-to-end. Risk: F1–F4 are code-level defects; F2’s silent `crate::missing` case is asserted from the read code path, not a successful probe. No repository files were modified.
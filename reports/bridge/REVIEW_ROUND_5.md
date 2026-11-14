I'll start by reading the review materials.MILESTONE: bridge post-MVP (review round 5)
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 2  MINOR: 2

FINDINGS

**C1 — CRITICAL — unqualified-name rewriting produces silent wrong code (shadowing).**
`src/frontend/package.cpp:232-282` `collectLocals()` only descends `Expr::If` and `Expr::Block`; it never traverses `Binary`, `Call`, `Unary` or `Cast` operands, and it stores all locals in one flat `std::set` with no lexical scope or declaration position. `src/frontend/package.cpp:359-367` (Call) and `:421-440` (Name) then consult that set.
Fresh Debug probe: with `use mods::m::X;` (`X = 10`), `let a = { let X: i32 = 1; X } + 2; return a;` exits **12**, spec-correct is **3**; compiler also emits `warning[W0001]: unused local X`, proving the tail `X` was rewritten to the import. The same flat set suppresses imported call rewriting (`src/frontend/package.cpp:359-367`), e.g. `let a = { let g: i32 = 1; g }; return g() + a;` with `use mods::m::f as g;` emits `E0201 unknown function 'g'`.
Spec: `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:488` — innermost local/parameter first; a local may shadow an import.
Correction: traverse every expression child; maintain scope/declaration-order stacks; rewrite a `Name`/`Call` only when no local of that name is in scope at that expression (or resolve names in sema instead of rewriting).
Acceptance: C1 probe returns 3; the imported-call variant compiles and returns 5; a local declared after a use does not suppress rewriting; contract fixtures added.

**M1 — MAJOR — root module identity and root import cycles are not enforced.**
`src/frontend/package.cpp:80-101`: `visiting` is keyed by the requested path; the root is loaded with the provisional key `"crate"` at `:658`, while `by_module[declared_path]` is populated during `load()` at `:116`/`:159-160`. `by_module` is consulted at `:98-99` before the cycle check can see the declared root identity, and the root is only re-keyed at `:666-672`, after its imports were traversed. The use loop also tests `module_root/<prefix>.lang` existence at `:186-201` before consulting `by_module`.
Fresh probes:
- Root `app.lang` declares `module app;`, imports `mods::child::go`; child imports `app::helper`. The root↔child cycle compiles and runs (exit 10) instead of `E0204`.
- Root `capp.lang` declares `module crate::app;`; child imports `crate::app::helper`. Loader reports `error[E0204]: unresolved module 'crate::app'` even though the root is loaded, because the root file is not at `--module-root/crate/app.lang`.
Spec: `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:481` (import cycles are errors) and `:477` (declared root identity; root need not reside under `--module-root`).
Correction: register the root's declared identity in `visiting`/`by_module` before traversing its uses; check `visiting` before `by_module`; resolve module identity before filesystem existence; re-key the root before imports.
Acceptance: root↔child cycle emits exactly one `E0204` cycle error; any import of the named root is diagnosed as a cycle; behavior independent of root-file location; contract fixture added.

**M2 — MAJOR — private-const-initializer E0203 has an empty source location.**
`src/frontend/parser.cpp:486-506` never sets `Const::file`; `src/frontend/package.cpp:603-604` calls `rewriteConst()` before `constant.file = loaded.path`; `rewriteConst()` emits E0203 with `constant.file` at `src/frontend/package.cpp:468-470`.
Fresh probe with the contract fixture: human output is `: error[E0203]: 'mods::priv::SECRET' is private` (no path), JSON is `"primary_span":{"file":"",...,"line":1,"column":1}`. The contract only greps E0203 (`tests/bridge/bridge_contract_test.sh:253-254`), so it misses this.
Spec: `spec/compiler_toolchain_spec_v2_1/06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:78-90` and `:169-190` require a file path plus 1-based line/column.
Correction: set `constant.file` before `rewriteConst` or in `parseConst`.
Acceptance: JSON `primary_span.file` is `mods/sneaky.lang` with line 3/column 21; human diagnostic starts with the module path; contract asserts the span, not only the code.

**m1 — MINOR — gate count evidence is inconsistent.**
`reports/bridge/REVIEW_REQUEST.md:5` and `PROJECT_LEDGER.md:121-122` claim 62 checks/62/62. `reports/bridge/checks.tsv` has 61 PASS data rows (62 lines including the header); `reports/bridge/run_checks.sh` has 34 explicit `run` calls plus 27 loop invocations = 61. Correct the claim or record the missing check and regenerate the log.

**m2 — MINOR — staged-artifact and diff-check evidence is inaccurate.**
`reports/bridge/FIXES_ROUND_4.md:6` says `diff.sha256` is "not staged"; `git status --porcelain` shows `A reports/bridge/diff.sha256` (97 staged files). It is excluded from `Bridge.diff` by declaration, but it is staged. `reports/bridge/run_checks.sh:104` runs `git diff --check`, which checks only unstaged changes; with everything staged it is vacuous. `git diff --cached --check` reports 8 whitespace issues, including `reports/bridge/REVIEW_ROUND_3.md:1`, which begins with the concatenated stray text `I'll start by reading the review request and scope documents.VERDICT: NEEDS_CHANGES`.
Correction: use `git diff --cached --check` in the gate, correct the staging statement, and repair/regenerate `REVIEW_ROUND_3.md`.

VERIFIED (independent)
- `reports/bridge/Bridge.diff` sha256 `c030e143d369793434fc6b64e582a43faceee10adae3d3ada9af2878548ea7be` matches `reports/bridge/diff.sha256`.
- Applying `Bridge.diff` to base `c8139176bfb88499c3d2e8742c15da72473bcb4c` reproduces 96/96 present staged files byte-identically; only the excluded `reports/bridge/diff.sha256` is absent. Reverse-applying to an index-materialized tree yields the base archive plus only `reports/bridge/diff.sha256`.
- Fresh Debug configure/build (LLVM 19.1.7), `ctest --preset debug`: 15/15 passed.
- Bridge contract run from a fresh writable cwd: **40/40**, failures 0.
- Round-4 items: same-module call and argument rewriting pass; root `module crate::app` self-call passes (contract); own-before-import E0202 passes; const/import collision E0202 passes; const declared-type poison emits exactly one E0301 (no E0201 cascade); 200-hop chain emits exactly one E0703; missing module emits only E0204; private import E0203 uses the correct use-site file. Only the private-const-initializer span (M2) and root-cycle coverage (M1) fail.
- The repository was not modified; probes and builds ran only in `/home`.

EVIDENCE: `reports/bridge/checks.tsv`, `reports/bridge/test_counts.tsv`, `reports/bridge/Bridge.diff`, `reports/bridge/diff.sha256`, `reports/bridge/FIXES_ROUND_4.md`, `reports/bridge/REVIEW_ROUND_3.md`, `tests/bridge/bridge_contract_test.sh`; spec `01_LANGUAGE_SPEC.md:477-488` and `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:78-90,169-190`.

Skipped: ASAN/UBSan reruns (relied on recorded 9×15/15 evidence); no code changes made. Risk: C1 is a silent miscompile, so do not accept the bridge until the fresh-build regression is added.
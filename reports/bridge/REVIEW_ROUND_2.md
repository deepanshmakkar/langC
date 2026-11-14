I'll start by reading the review request and scope documents.VERDICT: NEEDS_CHANGES

CRITICAL: 0  MAJOR: 8  MINOR: 7

Scope note: I did not require deferred M7 traits, M5/M6 ownership/borrow checking, or M12 stdlib APIs. The findings below are within the approved module/import, `i32 as i32`, restricted-CTFE and diagnostics bridge obligations.

## Evidence

- Diff matches the working tree: `git diff HEAD | sha256sum` = `a9b7cb2083bb470f8f096a144f9b19ac33a93e63e1a7448ad55924f7deb98d45`, identical to `reports/bridge/Bridge.diff`.
- Reverse apply: `git apply --check -R reports/bridge/Bridge.diff` → rc 0. `git diff --check` → rc 0. 89 changed paths; `Bridge.diff` is gitignored and not part of the diff.
- Independent bridge contract: 17 checks, 0 failures.
- Independent debug CTest: 12/15 in a read-only copy; the 3 failures were environmental (`m4` scripts writing `mktemp` under the read-only repo, and `version` run outside a Git worktree). Re-running those in a writable copy: M4 e2e 57/57, M4 differential 9/9, version contract pass. Unit/frontend/sema/SSA/ownership/help tests passed.
- I did not independently rerun the full 9-configuration ASAN/UBSAN matrix; saved logs were inspected only. No repository files were modified.

## Findings

### M1 — MAJOR — Root module cannot be imported by a child
`src/frontend/package.cpp:139-159`; item-target mismatch also at `src/frontend/package.cpp:388,443-456`

- **Clause:** `01_LANGUAGE_SPEC.md:478-480,489`; `SCOPE_AMENDMENT_PROPOSAL.md:13-22`.
- **Evidence:** Root `module app; use child::run; pub fn helper...` with child `module child; use app::helper;` produced `mods/child.lang:2:1: error[E0204]: unresolved module 'app'`. The loader always maps the import prefix to `<module-root>/app.lang` and never checks the already-loaded root module in `by_module`. With an `app.lang` file it becomes a duplicate identity instead. The item table also targets `app::main` as mangled `5_app__main` while mangling deliberately skips root `main`, so a future root `main` import would target a missing symbol.
- **Correction:** Resolve a use prefix against loaded modules/root identity before constructing a filesystem path; return the loaded root for its own module path. Keep the root-main item target consistent with the emitted `main`.
- **Acceptance:** A root module imported by a child compiles and runs, including when `--module-root` is unnecessary; no duplicate-identity error for the package’s own root; missing external modules still produce one `E0204`.

### M2 — MAJOR — Nested-block local shadow silently calls an import
`src/frontend/package.cpp:190-210`, call site `src/frontend/package.cpp:270`

- **Clause:** `01_LANGUAGE_SPEC.md:488`; `SCOPE_AMENDMENT_PROPOSAL.md:17-19`.
- **Evidence:** With `use m::f; fn main()->i32 { { let f: i32 = 1; return f(); } }`, `check` returned 0 with only `W0001 unused local f`; `run` returned 9, calling the imported function. `collectLocals` records only top-level `let` names and never inserts names from nested blocks.
- **Correction:** Collect all block-scope `let` bindings, including nested blocks and if/else arms, and resolve the call against the innermost binding. Do not rewrite a shadowed local into an import.
- **Acceptance:** The fixture is rejected as a call to a non-function, while genuinely imported calls and valid nested local calls still work. No silent wrong-code path.

### M3 — MAJOR — Bundled module paths are not reserved
`src/frontend/package.cpp:139-159`; `src/frontend/parser.cpp:335-390`

- **Clause:** `01_LANGUAGE_SPEC.md:496-506`; `SCOPE_AMENDMENT_PROPOSAL.md:15-22`; `TRACEABILITY.md` bundled-path row.
- **Evidence:** `module core;` checked rc 0. `use core::thing;` with `module-root/core/core.lang` checked rc 0. Without a module root, `use core::Option;` produced `E0204: '--module-root' is required to load 'core'` instead of a clear bundled-path/M12 unsupported diagnostic.
- **Correction:** Reserve `core`, `alloc`, `io`, `fmt`, and `math` for module headers, use prefixes, and package-module definitions before filesystem resolution. Reject redefinition/shadowing with a clear bundled-module diagnostic; never load a package file for them.
- **Acceptance:** All five names are rejected as package module definitions/import prefixes with a clear “bundled module, not available before M12” diagnostic; no `<module-root>/core.lang` lookup occurs.

### M4 — MAJOR — CTFE rejects the approved cast and legal const initializers
`src/sema/analyzer.cpp:241-337`, literal check `:248-257`

- **Clause:** `01_LANGUAGE_SPEC.md:291-297,393,398`; `SCOPE_AMENDMENT_PROPOSAL.md:23-29`; `TRACEABILITY.md:25`.
- **Evidence:** `const C: i32 = (2 as i32) + 1;` → `E0305 constant operands are incompatible`; `const C: i32 = if true {3} else {4};` and `const C: i32 = {5};` → `E0305 expression is not allowed in a constant`; `const C: bool = 1 < 2;` → `E0305 unsupported constant operation`; `const MIN: i32 = -2147483648;` → `E0305 constant negation requires 'i32'`. The switch has no Cast, If, Block, or relational cases, and evaluates both binary operands without short-circuit/branch selection.
- **Correction:** Evaluate explicit `i32 as i32` casts, selected `if` branches, constant tail blocks, relational/logical operators with runtime short-circuit rules, and the signed-minimum literal special case. If a narrower subset is intentional, record the exact narrowing in `TRACEABILITY.md` and fixtures instead of claiming evaluator agreement.
- **Acceptance:** The listed const programs are accepted with the correct values; `const C: bool = false && (1/0 == 0);` does not evaluate the dead branch; illegal const calls/traps still produce `E0305`.

### M5 — MAJOR — Const items are flattened globally, breaking privacy, imports and duplicates
`src/frontend/package.cpp:393-436` (function-only item table), `:461-464` (flatten consts); `src/sema/analyzer.cpp:201-239,539-552` (bare-name global index)

- **Clause:** `01_LANGUAGE_SPEC.md:285-297,485-489`; `SCOPE_AMENDMENT_PROPOSAL.md:13-22`; item-import obligation.
- **Evidence:** A module with private `SECRET` and public `PUB` allowed root `return SECRET + PUB;` with no import, `check` rc 0. `use m::PUB;` and `use m::PUB as P;` failed with `E0201 unknown imported item`; `return m::PUB;` failed with `E0701 path expressions are unsupported`. Two modules each declaring `const X` produced `E0202 duplicate constant 'X'` at the root use line. A module const division-by-zero was reported against the root file.
- **Correction:** Preserve module identity and source/file on const items; add consts to the item table, import/alias/qualified resolution and visibility checks; diagnose duplicates within the correct namespace; do not flatten bare names. If module consts are out of scope, reject them clearly rather than exposing them globally.
- **Acceptance:** Private module const is inaccessible (`E0203`/not visible); public const imports, aliases and qualified access work; same-named consts in different modules do not collide; module const diagnostics point to the module file.

### M6 — MAJOR — CTFE limits reset per dependency and the 64 MiB budget is absent
`src/sema/analyzer.cpp:226-227`; per-call limit `:241-246`; no package allocation accounting

- **Clause:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:152`; `SCOPE_AMENDMENT_PROPOSAL.md:28-29`; `TRACEABILITY.md:25`.
- **Evidence:** A 160-deep and a 2000-deep const-dependency chain both `check`ed rc 0. `evalConstName` creates fresh `steps = 0` and depth 0 for every dependency, so the 1,000,000-step and depth-128 limits apply only within one constant’s expression, not the dependency chain. No 64 MiB evaluator allocation accounting exists.
- **Correction:** Carry cumulative steps and dependency depth across the whole const evaluation, enforce 1,000,000 steps per constant and 128 dependency depth, and account evaluator-owned allocations against a 64 MiB package budget; emit `E0703`.
- **Acceptance:** A 129-deep dependency chain and a >1,000,000-step constant produce `E0703`; a 64 MiB allocation budget is observable; shallow constants still pass.

### M7 — MAJOR — Module diagnostics use the root source for JSON spans and fallback snippets
`src/driver/main.cpp:110-112,115-124`; `src/frontend/diagnostic.cpp:99-104,200-217`

- **Clause:** `01_LANGUAGE_SPEC.md:478-489`; module diagnostic requirement; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` quality gates.
- **Evidence:** A duplicate `pub fn f` in `mods/bad.lang` reported human `mods/bad.lang:3:5`, but JSON reported `"file":"mods/bad.lang"` with `"start":{"line":3,"column":25}` and `"end":{"line":4,"column":1}` because `formatJson` receives only the root `SourceFile`. Diagnostics whose file is not in `compilation.sources` fall back to the root snippet entirely.
- **Correction:** Select the matching `SourceFile` per diagnostic for both human and JSON formatting; use a null/empty source for unknown files rather than the root. Ensure const diagnostics carry their declaring module file.
- **Acceptance:** JSON line/column/caret agree with the human diagnostic for every module file; an unloaded child diagnostic never shows root source text.

### M8 — MAJOR — The 16 MiB source cap does not bound memory, and filesystem errors can throw
`src/frontend/package.cpp:60-68,95-102,155`

- **Clause:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:154`.
- **Evidence:** A 17,825,810-byte source produced `E0704`, but `readFile` first reads and copies the entire file into an `ostringstream` and `std::string` before the size check. The check therefore cannot prevent allocation for a large file. `std::filesystem::exists(child)` uses the throwing overload; permission/IO errors are uncaught.
- **Correction:** Stat the file with an `error_code` before reading, stream-read at most 16 MiB plus one byte, and use the non-throwing filesystem overload or catch `filesystem_error` and emit `E0204`.
- **Acceptance:** A 17 MiB file is rejected as `E0704` without reading beyond the cap; a permission-denied module path produces `E0204`, not an uncaught exception.

### m1 — MINOR — Duplicate identity/header mismatch produces cascading `E0201`
`src/frontend/package.cpp:74-77,126-130,393-397`

- **Clause:** `01_LANGUAGE_SPEC.md:478,481`.
- **Evidence:** Root `module app; use app::x;` plus `mods/app.lang` produced `E0204 duplicate module identity` followed by `E0201 unknown imported item 'app::x'`; a header mismatch likewise produced `E0204` plus `E0201`.
- **Correction:** Record the duplicate/mismatched identity in `failed_identities_` and skip dependent import resolution for that module.
- **Acceptance:** One root-cause `E0204`; no cascading `E0201` from the failed module.

### m2 — MINOR — Module graph is traversed in source order, not lexicographic import order
`src/frontend/package.cpp:138-159`

- **Clause:** `01_LANGUAGE_SPEC.md:481`.
- **Evidence:** Root importing `z` then `a` reported duplicate declarations in `mods2/z.lang` before `mods2/a.lang`. `uses` is copied and iterated in source order.
- **Correction:** Sort imports by module path before DFS loading/diagnostic emission, preserving depth-first lexicographic order.
- **Acceptance:** The same fixture reports `a.lang` before `z.lang`; module loading order is deterministic and lexicographic.

### m3 — MINOR — `--module-root` is missing from help
`src/driver/main.cpp:90-98`

- **Clause:** Approved CLI/module-root obligation; `SCOPE_AMENDMENT_PROPOSAL.md:13-22`.
- **Evidence:** `langc --help | grep -c -- --module-root` returned 0.
- **Correction:** Document `--module-root=<dir>` in `print_help`.
- **Acceptance:** Help contains the option and its valid commands; `langc_help` still passes.

### m4 — MINOR — Reserved type names are accepted as module components and aliases
`src/frontend/parser.cpp:335-390`; reserved list `01_LANGUAGE_SPEC.md:31`

- **Clause:** `01_LANGUAGE_SPEC.md:31`.
- **Evidence:** `module i32;` checked rc 0; `use m::f as i32;` checked rc 0.
- **Correction:** Reject reserved type names for module path segments and import aliases, as the parser already does for declarations.
- **Acceptance:** Both fixtures produce `E0101`; ordinary identifiers and non-reserved aliases remain accepted.

### m5 — MINOR — Const/function same-name collision is not diagnosed
`src/frontend/package.cpp:377-390`; `src/sema/analyzer.cpp:201-210`

- **Clause:** `01_LANGUAGE_SPEC.md:487,490,522` (duplicate declarations; `E0202`).
- **Evidence:** `const F: i32 = 1; fn F() -> i32 { return 2; }` checked rc 0; `return F();` ran rc 2, while `return F` ran rc 1. The declaration namespace is split between functions and consts.
- **Correction:** Apply one duplicate-declaration check across functions and consts in the same module and emit `E0202`.
- **Acceptance:** The fixture is rejected with `E0202`; distinct const/function names still work.

### m6 — MINOR — Const cycles emit duplicate `E0305` plus downstream `E0201`
`src/sema/analyzer.cpp:219-225`

- **Clause:** `01_LANGUAGE_SPEC.md:297`.
- **Evidence:** A two-const cycle emitted two `E0305 constant cycle` diagnostics and then `E0201 unknown name 'A'` in `main`.
- **Correction:** Emit one diagnostic per cycle and suppress dependent const-name errors once a cycle is known.
- **Acceptance:** One `E0305` for the cycle, no `E0201` cascade.

### m7 — MINOR — Bridge contract test is not reproducible from a clean working directory
`tests/bridge/bridge_contract_test.sh:5`

- **Clause:** Gate evidence/test reproducibility; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` quality checks.
- **Evidence:** From a clean writable directory without `.tmp`, the script exited 1 with `mktemp: failed to create directory via template '.../.tmp/langc-bridge.XXXXXX': No such file or directory`; it assumes `.tmp` already exists. It passed 17/17 after `mkdir -p .tmp`.
- **Correction:** Add `mkdir -p "${PWD}/.tmp"` before `mktemp`, consistent with the other contract tests.
- **Acceptance:** The script passes 17/17 from a fresh directory with no pre-created `.tmp`.
I'll start by reading the review materials and verifying the repository state.MILESTONE: BRIDGE-POST-MVP (round 4, base `c8139176`)
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 4  MINOR: 3
FINDINGS: M1 `src/frontend/package.cpp:360`, M2 `src/frontend/package.cpp:462`, M3 `src/frontend/package.cpp:576`, M4 `reports/bridge/diff.sha256`, m1 `src/sema/analyzer.cpp:245`, m2 `src/sema/analyzer.cpp:257`, m3 `tests/bridge/bridge_contract_test.sh`
EVIDENCE: `reports/bridge/{REVIEW_REQUEST.md,REVIEW_SCOPE.md,SCOPE_AMENDMENT_PROPOSAL.md,TRACEABILITY.md,FIXES_ROUND_3.md,Bridge.diff,diff.sha256,checks.tsv,run_checks.out,test_counts.tsv,logs/}`; independent probes and builds under `/home/debianuser/.npm/_logs/rv4` (`probes/`, `p11/`, `bld/`)

## Independently verified (not taken on trust)

- **Identity/diff:** `sha256sum reports/bridge/Bridge.diff` = `91afb81f…a1331`; `git apply --reverse --check --cached reports/bridge/Bridge.diff` on HEAD → clean; clean HEAD export + apply Bridge.diff → all 94 covered files byte-identical to the staged index (0 mismatches). Bug below in the hash artifact itself (M4), not the diff content.
- **Build/tests:** fresh out-of-tree Debug build `-DLANGC_WARNINGS_AS_ERRORS=ON` (clang 19) + `ctest` 15/15; clang ASan preset build + `ctest` 15/15; `tests/bridge/bridge_contract_test.sh` 29/29 on that build. I did **not** re-execute the 9-config `run_checks.sh` matrix (it rewrites the read-only repo); I checked `checks.tsv`/`test_counts.tsv`/`logs` for internal consistency only.
- **Round-3 claims confirmed:** module const identity/import/alias in bodies; one `E0305` for cycles and no `E0201` at use sites; root `crate` self-import; header mismatch single `E0204` (no cascade); duplicate identity single `E0204`; lexicographic order (aa before zz); directory/unreadable module → path-only `E0204`; `use core::…` → `E0701`; module-root help present; per-diagnostic JSON module spans; `use` after items → `E0101`; casts `1 as bool`/`true as i32` → `E0301`, `B as i32` in const → `E0305`, `5 as i32 as i32` runs; const `if`/single-expression block/relational/arith/`-5`/`-2147483648` work; `1/0`, overflow, call-in-const → `E0305`; private const via `use` and qualified in a body → `E0203`.

## Findings

### M1 — MAJOR — Own-module calls drop argument rewriting and are never renamed
`src/frontend/package.cpp:360-361`:
```cpp
if (items.contains(qualify(module, original))) {
    break;
}
```
The `break` leaves the `switch` before `for (auto& argument : expression->arguments) expressions.push_back(...)` at `:374-377`, so (a) a call to a *same-module* function is not renamed even though `finish()` mangles every non-`crate` module's functions, and (b) the call's arguments are never visited, so imported names/consts inside arguments stay unrewritten.

Evidence (my build):
- `mods/selfcall.lang` (`pub fn go() { return helper(); }`, own `helper`) → `error[E0201]: unknown function `helper`` at `mods/selfcall.lang:3:29`, rc=1.
- `tc1.lang`: `use mods::vals::C; fn id(x: i32) -> i32 { return x; } fn main() -> i32 { return id(C); }` → `error[E0201]: unknown name `C`` at `tc1.lang:3:30` + `E0301 argument 1 of `id` expects `i32`, found `error``.
- `mods/user.lang`: `helper(C)` → **both** `E0201 unknown function `helper`` and `E0201 unknown name `C``.
- Root with the header form §14.1 explicitly allows (`module crate::app;` + `fn helper`) → `error[E0201]: unknown function `helper``, also with `use crate::helper;` added. (`const` references in that same file do work, rc=4.)

Spec: `01_LANGUAGE_SPEC.md` §14.2 unqualified resolution ("current-module declarations, then explicit imports"), §14.1 root header; §5.5 unaffected.

Correction: when the callee resolves to the current module, set `target = found->second` instead of `break` (root names equal themselves, so no-op) and always enqueue `expression->arguments` after the callee switch. Keep the `locals` short-circuit.

Acceptance: `mods/selfcall.lang` runs 3; `tc1.lang` runs 5; root-with-`module crate::app;` runs 8; module calling own fn with an imported const argument compiles; a contract fixture covers each.

### M2 — MAJOR — Private consts are readable cross-module through const initializers
`src/frontend/package.cpp:462-467` (`rewriteConst`, qualified `Name`) rewrites via `items.find(key)` with no `isPublic`/`E0203` check, while `rewriteFunction` does check (`:348`, `:417`).

Evidence: `mods/priv.lang` (`const SECRET: i32 = 9; pub const OPEN: i32 = 2;`), `mods/sneaky.lang` (`use mods::priv::OPEN; const STOLEN2: i32 = mods::priv::SECRET + OPEN; pub fn peek3() -> i32 { return STOLEN2; }`), root calls `peek3()` → `check` rc=0, `run` rc=11 (9+2 leaked). Same access via `use` or in a function body correctly yields `E0203`.

Spec: §14.2 "A cross-module declaration must be `pub`; same-module private access is permitted"; §14.3. This is the SCOPE §9.1 visibility obligation.

Correction: mirror the function path — compute `prefix`/`item`, and if `prefix != module && !isPublic(prefix, item)` emit `E0203` at the expression span (and do not rewrite).

Acceptance: the `sneaky.lang` probe fails with exactly one `E0203` at the `SECRET` span; no value leak; body/use cases unchanged.

### M3 — MAJOR — Import binding vs module-level `const` collision is undiagnosed and the import silently wins
`src/frontend/package.cpp:576-581` scans only `loaded.program.functions`; `loaded.program.constants` is never checked. `imports.find` is also consulted before own-module `items` in `rewriteFunction`/`rewriteConst` (`:363`, `:427`, `:468`), i.e. the opposite of the §14.2 order.

Evidence: `mods/collide.lang` (`use mods::vals::C as LOCAL; pub const LOCAL: i32 = 100; pub fn pick() -> i32 { return LOCAL; }`) → `check` rc=0 (no `E0202`), `run` rc=5 (imported `C` used, module's own `100` ignored).

Spec: §14.2 "an import that conflicts with a declaration in the same module is `E0202`" and the stated resolution order (current-module declarations before explicit imports).

Correction: iterate both functions and constants in the collision loop (and, for determinism, treat any declaration hit as `E0202`; when a collision exists, diagnostics — not a silent value choice — must result).

Acceptance: probe yields rc=1 with one `E0202` at `use mods::vals::C as LOCAL;`; no `run` value.

### M4 — MAJOR — `diff.sha256` in the index does not match `Bridge.diff`, and the tree is dirty
Staged blob: `2c31b34681a24758c36e21a3ae84427ea2c7994d8c7dfd7c07387ac78d826347`; actual: `91afb81ffc8369684c16500ee18378df3f8fe8c23819c48eaf498fe0e45a1331`. `git status --porcelain` → `AM reports/bridge/diff.sha256`; `git diff` shows the one-line unstaged correction. So the index (the reviewed tree) fails the claimed handoff identity, and worktree ≠ reviewed diff in that file. `Bridge.diff` also omits `reports/bridge/diff.sha256` while `REVIEW_REQUEST.md` says it excludes only itself.

Spec/gate: AGENTS milestone loop step 7 ("confirm the working tree still matches the reviewed diff") and FIXES_ROUND_3 M5.

Correction: regenerate the checksum after the final `Bridge.diff`, stage it, and state the exclusion set explicitly in `REVIEW_REQUEST.md` (self-referential files excluded: `Bridge.diff`, `diff.sha256`), or checksum the diff from a clean commit.

Acceptance: clean checkout, `sha256sum -c reports/bridge/diff.sha256` passes; `git status --porcelain` has no unstaged entries; diff content still reverse-applies.

### m1 — MINOR — Const declared-type mismatch duplicates `E0301` and cascades `E0201`
`src/sema/analyzer.cpp:245-247` adds `E0301` and returns without inserting into `const_failed_` (unlike `:241`).

Evidence: `const BAD: bool = 5; const REF: i32 = BAD; fn main() -> i32 { return BAD; }` → `E0301` twice at `:1:1` plus `E0201 unknown name `BAD`` at `3:27`; forward-order variant gives `E0301` twice at `2:1`.

Spec: §5.5 (const diagnostics); the round-3 m2 intent ("constant failures poison") should include this branch.

Correction: `const_failed_.insert(name);` before returning (keep the single `E0301` at the definition).

Acceptance: probe emits exactly one `E0301`, zero `E0201`; existing const cycle/limit probes unchanged.

### m2 — MINOR — `E0703` repeats for long chains and the depth budget counts 3 units per const hop
`src/sema/analyzer.cpp:257` charges `depth > 128` with `depth` advanced at `:219`, `:237`, `:276` (+3 per const reference: expression → name → next definition).

Evidence: forward chain lengths 100/127/200 produce 2/2/4 `E0703` at distinct lines; first failure appears at 44 forward consts, while the same 60 consts in declaration order succeed (memoized) — asymmetry not documented and the "one limit diagnostic per root cause" claim does not hold beyond ~90 hops. The contract's 61-hop fixture passes only because it stops at the first fail.

Spec: §5.5 allows a bounded evaluator; this is diagnostic-quality/consistency, not semantics.

Correction: on limit exhaustion mark the whole active stack (and the current name) failed, or use a limit-hit flag so later top-level consts do not re-report; optionally count one depth unit per const hop so the effective bound matches the documented 128.

Acceptance: 200-hop forward chain → exactly one `E0703`, no `E0305`/`E0201`; 60-hop declaration-order chain unchanged.

### m3 — MINOR — Contract suite has no coverage for the classes above
`tests/bridge/bridge_contract_test.sh` (29 checks) has no fixture for: (a) call to a same-module function / arguments that need rewriting, (b) a root file whose header is not literally `module crate;` (the existing `root_import` fixture uses `module crate;`, which is unmangled, so M1 is invisible), (c) private qualified const in a const initializer, (d) import/const `E0202` collision, (e) const declared-type mismatch. All five regressions therefore pass the gate.

Correction/acceptance: add one fixture per case above (exit code + diagnostic code assertions), bringing the suite to ≥34 checks; the suite must fail on the current tree.

## Scope note
Only the owner-approved bridge obligations were judged. M7 traits/generics/coherence, M5/M6 ownership/borrow and M12 stdlib APIs were not required; no repository files were modified.
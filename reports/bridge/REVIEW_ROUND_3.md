VERDICT: NEEDS_CHANGES
MILESTONE: bridge post-MVP
CRITICAL: 0  MAJOR: 6  MINOR: 4
FINDINGS: M1–M6, m1–m4
EVIDENCE: `reports/bridge/{REVIEW_REQUEST.md,REVIEW_SCOPE.md,SCOPE_AMENDMENT_PROPOSAL.md,TRACEABILITY.md,checks.tsv,run_checks.out,test_counts.tsv,diff.sha256,Bridge.diff}`; independent probes under `$HOME/review3*`

Scope respected: only the owner-approved bridge obligations were tested. M7 traits/coherence/generics, M5/M6 ownership/borrow checking, and M12 stdlib APIs were not required.

## Verified fixed

- Named root module imported by child (`module app` + child `use app::helper`) runs `rc 7`.
- Nested local shadow now fails cleanly with `E0701 calling a local value...`, not a silent imported call.
- All five bundled paths (`core`, `alloc`, `io`, `fmt`, `math`) and all reserved module/alias names are rejected; `--module-root` help is present.
- Module const privacy/import/alias/qualified access works in function bodies; module-file JSON spans are correct; const/function duplicate is `E0202`.
- CTFE `i32 as i32`, `if`, single-expression block, relational, and `-2147483648` work in root and module consts.
- Bounded 16MiB read and non-throwing `exists()` work; 20MiB source gives `E0704`, not an exception.
- Duplicate module identity now gives a single `E0204` with no cascade.
- Lexicographic module order works; header/path ordering is deterministic.
- Fresh-directory bridge contract: 17/17 PASS.
- Saved gate: 62/62 checks, 9 configurations × 15/15. Independent CTest copy: 12/15; the three failures are environmental (m4/version tests hardcode the read-only repo `.tmp`). Direct version output is correct.

## Findings

### M1 — MAJOR — Const initializers are not rewritten for module identity/imports
`src/frontend/package.cpp:513`, `src/frontend/package.cpp:523`; `src/sema/analyzer.cpp:209`

Only functions are passed through `rewriteFunction()`. Consts are later mangled, but their initializers still reference bare names. Module `BASE`/`OWN = BASE + 1` fails with `E0201 unknown constant 'BASE'` and use-site `E0201 unknown name '4_mods1_c__OWN'`. Root `const R = X + 1` with imported `X` fails the same way. Module const cycles consequently emit no `E0305`, only `E0201`.

Spec: `01_LANGUAGE_SPEC.md` §5.5 (const initializer refs) and §14.2 (use resolution).

Correction: resolve/rewrite const initializers with the same module/import/local-shadow context as functions before mangling, or evaluate them with a module-qualified const table. Do not mangle the definition name in a way that leaves its initializer stale.

Acceptance: module `BASE`, `OWN = BASE + 1` imported into root runs 5; root `const R = X + 1` with `use m::X` runs; qualified/aliased const refs work; module const cycle produces exactly one `E0305` and no `E0201`/internal mangled names.

### M2 — MAJOR — Root `crate` identity cannot be imported by a child; false module cycle
`src/frontend/package.cpp:166` checks `visiting` before `src/frontend/package.cpp:170` checks `by_module`

A root with no header, or explicit `module crate;`, is loaded while `crate` remains in `visiting`. Child `use crate::helper` therefore reports `E0204 module cycle through 'crate'` even though the root is already loaded. The equivalent named-root case (`module app`, child `use app::helper`) works.

Spec: `01_LANGUAGE_SPEC.md` §14.1 (root identity/loading) and §14.2 (imports/cycles).

Correction: consult `by_module` before `visiting`, or remove the root key from `visiting` once the root is registered. Preserve genuine cycle detection.

Acceptance: both no-header and explicit `module crate;` roots can be imported by a child and run; named-root case still works; a genuine child↔root cycle reports one `E0204`, no false cycle.

### M3 — MAJOR — CTFE depth limit emits `E0703` plus 43 spurious `E0305` errors
`src/sema/analyzer.cpp:255`, `:274`, `:237`, `:330-331`

For `A0=A1+1; ...; A{d}=1`, `d=42` passes, but `d=43` fails with exactly one `E0703` and 43 `E0305 constant operands are incompatible` errors plus a use-site `E0201`. Each dependency traverses Binary → Name → `evalConstName` → `evalConst`, consuming multiple depth units, so only 42 forward dependencies fit before the 128 cap. The boundary may be intended as total expression depth, but the 43 bogus compatibility errors are not.

Spec: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:152` (depth 128, `E0703`); `01_LANGUAGE_SPEC.md` §5.5 (cycle/trap/budget diagnostics).

Correction: count depth consistently with the documented rule, poison a const once `E0703` is emitted, and suppress dependent `E0305`/`E0201` diagnostics. Add explicit boundary tests.

Acceptance: a chain within the documented depth rule evaluates; the first over-cap chain emits exactly one `E0703`; no `E0305` “operands incompatible” cascade and no internal mangled-name `E0201`; backward/memoized chains remain correct.

### M4 — MAJOR — Missing 64MiB CTFE evaluator allocation budget
`src/sema/analyzer.cpp:255` only checks depth and steps; no allocation accounting exists in the evaluator.

Spec: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:152` requires 64MiB of evaluator-owned allocations per package and `E0703` when exceeded.

Correction: add an evaluator allocation counter (or document and enforce why the current subset cannot allocate) and emit `E0703` at the cap. Add an instrumented limit test.

Acceptance: exceeding the package allocation budget produces exactly one `E0703`; ordinary consts are unaffected; the limit is cumulative across dependencies.

### M5 — MAJOR — Saved diff hash does not identify the reviewed diff; gate predates the final diff
`reports/bridge/diff.sha256:1`, `reports/bridge/Bridge.diff:802`, `reports/bridge/run_checks.sh:104`

`diff.sha256` records `2c31b34681a24758c36e21a3ae84427ea2c7994d8c7dfd7c07387ac78d826347`, but the actual `Bridge.diff` and staged diff both hash to `a4e598f87dd381a0882d4a848f854fa097e12bf382462ed6823fac6fa82b1fd7`. The recorded hash line was added inside `Bridge.diff` itself, making it circular/stale. `checks.tsv` is timestamped 08:18:01, `diff.sha256` 08:18:07, and `Bridge.diff` 08:18:11. The gate only runs `git diff --check`; it never verifies the hash.

Spec/process: `reports/bridge/REVIEW_REQUEST.md:4` exact-diff requirement; AGENTS milestone evidence loop.

Correction: regenerate the hash from the final staged diff after all edits, keep the hash file outside the diff (or exclude it), add an explicit hash-equality check to the gate, and rerun the gate after the final diff.

Acceptance: `sha256sum reports/bridge/Bridge.diff` equals `diff.sha256` equals `git diff --cached`; the hash line is not self-referential; reverse apply succeeds; gate timestamps are after the final diff; 62/62 remain.

### M6 — MAJOR — Gate lacks regression coverage for most round-2 fixes
`tests/bridge/bridge_contract_test.sh:40-122`

The contract has 17 checks. It does not cover root import (especially `crate`), nested shadowing, bundled reservation, const privacy/import/alias/qualified, module JSON spans, CTFE min/if/block/limits, lexicographic order, `--module-root` help, reserved names, const/function duplicate, or header mismatch. The saved 62-check gate therefore passed while M1, M2, and m1 were present.

Spec: `SCOPE_AMENDMENT_PROPOSAL.md` gate requirement for positive/negative/diagnostic/evaluator fixtures; AGENTS milestone loop.

Correction: add fixtures/CTest cases for each obligation, including expected single-diagnostic assertions and the header-mismatch/unreadable-file cases.

Acceptance: the new tests fail on the current defects and pass after fixes across the 9 configurations; `Bridge.diff` evidence references them.

### m1 — MINOR — Header mismatch still cascades `E0201`
`src/frontend/package.cpp:145`, `src/frontend/package.cpp:467`

A child whose header declares `other` but whose path expects `y` gets the correct `E0204 module header does not match file path`, but the expected key is not inserted into `failed_identities_`. It is still registered in `by_module`, so even an unused `use y::thing` produces `E0201 unknown imported item 'y::thing'`.

Spec: `01_LANGUAGE_SPEC.md` §14.1: header mismatch is `E0204`.

Correction: mark the expected key failed and skip item lookup/import validation for that module, or return before registering `by_module`. Add a header-mismatch test.

Acceptance: one `E0204`, no `E0201` or mangled names, even when the import is unused.

### m2 — MINOR — Failed/cyclic consts cascade at use sites
`src/sema/analyzer.cpp:609`, `:613`, `:627`; `const_failed_` at `:923` is not consulted by `analyzeName`

Root cycle `A=B; B=A` used by `main` emits `E0305` plus `E0201 unknown name 'A'`. A module const `5 / 0` emits the correct module `E0305` but also a use-site `E0201 unknown name '4_mods1_c__BAD'`. Module cycles currently produce only `E0201` because of M1.

Spec: `01_LANGUAGE_SPEC.md` §5.5 (single cycle/trap diagnostic; `E0305`).

Correction: have `analyzeName` consult `const_failed_`/const definitions and suppress `E0201` for a const already diagnosed. After M1, emit one `E0305` for module cycles.

Acceptance: root and module cycles emit one `E0305`; division-by-zero const emits one module `E0305`; no use-site `E0201`/internal mangled names.

### m3 — MINOR — Human diagnostics use the root snippet for unreadable modules
`src/driver/main.cpp:116`, `:118`; `src/frontend/diagnostic.cpp:167`

When a module file cannot be read, there is no matching `SourceFile`, so `print_diagnostics()` falls back to the root source. The human diagnostic for `mods/u.lang` shows the root snippet, line 1 column 1. JSON already reports a zero span correctly.

Spec: `01_LANGUAGE_SPEC.md:58` (diagnostics carry spans); REVIEW_SCOPE diagnostics obligation.

Correction: pass `nullptr` when no exact source matches, and have `formatHuman` print the file path with no line/column/snippet. Keep JSON zero-span behavior.

Acceptance: a permission-denied/missing module reports `E0204` with the module path only, no root snippet or false line/column.

### m4 — MINOR — `readFile` accepts directory/short-read as empty or truncated source
`src/frontend/package.cpp:60-70`

If `open()` succeeds but `read()` fails, `gcount()` is 0 and `readFile` returns true. A module path that is a directory becomes an empty source and reports `E0204 duplicate module identity 'crate'` instead of “cannot read”. A genuine I/O error after a partial read could compile a truncated file.

Spec: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:154` (16MiB source cap); `01_LANGUAGE_SPEC.md` §14.1 (missing module file errors).

Correction: require the read to reach EOF within the cap (`gcount() < cap+1` or `peek()==EOF`) and `!bad()`; treat directory/short/error as `E0204 cannot read module file`; use `gcount()==cap+1` only for `E0704`.

Acceptance: directory, unreadable, and short-read modules give one `E0204`; no duplicate identity or parse of empty/truncated source; >16MiB gives `E0704`; exactly 16MiB proceeds to parsing.

## Evidence notes

- Exact staged diff and `Bridge.diff` bytes match at `a4e598f8...`; 93 staged paths, zero unstaged; reverse apply `rc 0`. Only `diff.sha256` is stale (M5).
- Saved gate `checks.tsv`/`run_checks.out`: 62/62 PASS; `test_counts.tsv`: 9/9 configurations at 15/15.
- Independent Debug CTest: 12/15; failures `langc_m4_e2e`, `langc_m4_differential`, `langc_version_contract` are all read-only `.tmp` path issues, not code failures. Direct version output is correct.
- No repository files were modified.

Skipped: M7/M5/M6/M12 requirements per scope; the 9-configuration matrix was not independently rerun, only saved evidence inspected. Risk: the stale `diff.sha256` means the saved gate cannot be assumed to correspond to the reviewed bytes until it is regenerated and rerun.
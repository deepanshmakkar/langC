I'll start by orienting in the repo and the review scope.MILESTONE: post-MVP bridge (`SCOPE.md` §9.1), round 1
VERDICT: **NEEDS_CHANGES**
CRITICAL: 0 MAJOR: 13 MINOR: 7

## Review basis

Verified the exact diff: `reports/bridge/Bridge.diff` sha256 matches the current `git diff c8139176bfb8`; reverse-apply succeeds. Read the normative spec and the changed source. Re-ran targeted probes with the prebuilt `build/release/langc`; a full rebuild/ctest was not possible in the read-only checkout, so the saved evidence in `reports/bridge/` was inspected rather than regenerated. No repository files were modified.

Basic module behavior works: header/path matching, item imports, aliases, private-item rejection, qualified calls, and basic cycle detection pass the 14 bridge contract checks; `reports/bridge/checks.tsv` contains 61 checks, all passing, and `test_counts.tsv` reports 9 configurations at 15/15.

## Major findings

### F1 — Nested block expressions are never name-resolved
`src/frontend/package.cpp:249-259,318-331`
**Normative:** `01_LANGUAGE_SPEC.md:485-489`; bridge scope `SCOPE.md:383-384`.
**Evidence:** `nested.lang` with `use mods::math::answer; ... if true { return answer(); }` fails with `error[E0201]: unknown function 'answer'` at `nested.lang:4:22`. `nested2.lang` with a block-expression call fails at `nested2.lang:4:20`. The same call in an `if` condition succeeds. `rewriteFunction` drains only the function body’s top-level blocks; the `If`/`Block` cases push nested blocks into `blocks` after the only drain loop, and nothing consumes them.
**Correction:** Drain the `blocks` worklist after the expression walk, or push block expressions into the same worklist and process until empty.
**Acceptance:** Imported calls inside `if`/`else`/block expressions resolve and execute; qualified private calls inside nested blocks produce `E0203`; add regression fixtures.

### F2 — Cast operands are skipped by the import rewrite
`src/frontend/package.cpp:260-341`
**Normative:** `01_LANGUAGE_SPEC.md:140-142,221,485-489`.
**Evidence:** `castcall.lang`: `use mods::math::answer; fn main() -> i32 { return answer() as i32; }` fails with `E0201 unknown function 'answer'` at `castcall.lang:3:27`. The expression switch has no `Expr::Kind::Cast` case, so its operand is never visited; path expressions inside casts are likewise not diagnosed.
**Correction:** Add a `Cast` case that visits `expression->operand`; audit every AST expression kind for missing children.
**Acceptance:** Imported calls in cast operands resolve and run; unsupported path expressions inside casts produce `E0701` until path expressions are implemented.

### F3 — Imports incorrectly shadow same-module declarations; no `E0202` conflict
`src/frontend/package.cpp:290-296,360-395`
**Normative:** `01_LANGUAGE_SPEC.md:487-488`.
**Evidence:** `shadow.lang` with `use mods::math::answer as helper; fn helper() -> i32 { return 1; } fn main() -> i32 { return helper(); }` compiles, runs with status 42, and emits a call to `@langc_fn_mods__math__answer` instead of the local `helper`. `conflict.lang` (no alias) behaves the same. The spec requires the current-module declaration to win and an import/declaration collision to be `E0202`.
**Correction:** When building the import namespace, detect collisions with module declarations and emit `E0202`; for unqualified lookup, resolve locals, then current-module declarations, then imports.
**Acceptance:** Both programs are rejected with `E0202`; a local may still shadow an import; an import is used only when no local/declaration conflicts.

### F4 — Duplicate module identities are not detected and silently coalesce
`src/frontend/package.cpp:119-122,429-447`
**Normative:** `01_LANGUAGE_SPEC.md:481`.
**Evidence:** `dupok.lang` declares `module mods::math;`, defines `pub fn answer() -> i32 { return 42; }`, and imports `mods::math::answer`, while `mods/math.lang` declares the same identity and defines a different `answer`. `check --module-root` exits 0 with no diagnostic; the child file is never loaded because `by_module` returns the root for the same identity. `run` then fails only because the root function was mangled to `mods__math__main`. Earlier `dupident2.lang`/`dupident3.lang` similarly produce `E0201 unknown imported item` rather than a duplicate-identity error.
**Correction:** Maintain a declared-identity → source-path map and reject a second distinct source with the same declared path before registering it. Apply the same check after the root re-key.
**Acceptance:** Root/child and child/child duplicate identities produce one deterministic module diagnostic before sema; the child is not silently discarded; a non-duplicate root header still works.

### F5 — A legal root module header breaks `build`/`run` entry lookup
`src/frontend/package.cpp:403-411`; `src/driver/main.cpp:168-178,185-198`
**Normative:** `01_LANGUAGE_SPEC.md:477,520`; `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:23`.
**Evidence:** `root_header.lang` containing `module app; fn main() -> i32 { return 7; }` passes `check` but `build`/`run` fail with `E0604: 'run' requires a root 'fn main'` at `root_header.lang:1:1`. The root function is mangled to `app__main`, while `find_main` searches for the literal name `main`.
**Correction:** Identify the entry by the root source/module declaration before mangling, or preserve an explicit entry-function mapping independent of the emitted symbol name. Ensure imported `main` functions are still rejected.
**Acceptance:** `run` on a root declaring `module app;` returns 7; `build --emit=exe` succeeds; an imported `main` still yields `E0604`; crate-root behavior is unchanged.

### F6 — Non-normative `bool` ↔ integer casts are accepted
`src/sema/analyzer.cpp:529-544`; `tests/bridge/bridge_contract_test.sh:91-100`
**Normative:** `01_LANGUAGE_SPEC.md:398-427,267`; no `bool` conversion is defined in §§10–11.
**Evidence:** The analyzer accepts any source/target in `{I32, Bool}` and emits an `E0301` message claiming “i32/bool casts are supported in the post-MVP bridge.” The bridge contract asserts `5 as bool`, `0 as bool`, and `true as i32` all execute. The spec says any cast not explicitly defined is rejected; `bool` is not an integer type in the cast rules.
**Correction:** Remove `bool` ↔ integer casting and make those cases negative tests. If this is intended as an approved language extension, stop and obtain an explicit owner/spec decision; it cannot be presented as normative M3 conformance.
**Acceptance:** `true as i32` and `5 as bool` are rejected with a stable diagnostic; normative integer casts remain accepted; the test suite no longer enshrines the extension.

### F7 — Module diagnostics are attributed to the wrong source and have wrong JSON spans
`src/sema/analyzer.cpp:674-680`; `src/driver/main.cpp:110-112`
**Normative:** `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:92-93,167-194`.
**Evidence:** A warning about an unused parameter in `mods/warn.lang` is printed at the root file’s `use` line (`warnuse.lang:2:18`), because `addWarning` sets `diagnostic.file` to `source_.path()` while the span belongs to the module. For a type error in `mods/bad.lang`, human output correctly says `mods/bad.lang:3:5`, but JSON reports the same file with start line 3 column 11 and end line 4 column 4, computed against the root source because `formatJson` receives only the root `SourceFile`.
**Correction:** Make diagnostics carry their source file/index and have both human and JSON formatters resolve the corresponding `SourceFile`; `addWarning` must use the current module file.
**Acceptance:** Module warnings point at the module parameter; JSON line/column and end positions equal the human diagnostic for every module; multi-source diagnostic ordering remains deterministic.

### F8 — Module I/O can exhaust memory or terminate instead of diagnosing
`src/frontend/package.cpp:56-66,87,140`; `src/driver/main.cpp:130-134`
**Normative:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:154` (16 MiB source limit, `E0704`); `01_LANGUAGE_SPEC.md:480` (unresolved module `E0204`).
**Evidence:** `readFile` reads the entire stream into an `ostringstream` and copies it before the 16 MiB check, so an oversized file can consume memory before `E0704`. Module existence uses the throwing `std::filesystem::exists` overload; `compile_file` does not catch around `loadPackage` (the only `try` starts after sema, at `main.cpp:153`), so a filesystem error can escape `main` instead of producing `E0204`.
**Correction:** Check file size with an error-code filesystem API before reading, bound the read, and use non-throwing `exists/status` or catch `std::filesystem_error` to emit `E0204`.
**Acceptance:** A file over 16 MiB yields `E0704` without an unbounded allocation; an unreadable module path yields `E0204` with exit 1 rather than an uncaught exception/abort.

## Remaining bridge obligations

### R1 — Restricted CTFE is absent
`src/frontend/parser.cpp:442-445`
**Normative:** `01_LANGUAGE_SPEC.md:289-297`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:152`; `SCOPE.md:386-387`.
**Evidence:** Top-level `const` is rejected as unsupported (`E0701`); there are no const items in the AST/HIR/MIR and no bounded compile-time evaluator.
**Correction:** Implement const declarations, typed constant HIR, dependency-ordered bounded evaluation, and the specified limits: 1,000,000 steps per constant, recursion depth 128, 64 MiB per package; `E0703` for budget exhaustion and `E0305` for cycles, forbidden operations, or compile-time traps. Use the same conversion/overflow/short-circuit semantics as runtime.
**Acceptance:** Positive/negative fixtures for dependency order, cycles, forbidden calls/allocations/references, non-constant branches, traps, and each resource limit; evaluator/backend agreement.

### R2 — Traits, coherence, and remaining Tier A items are absent
`src/frontend/parser.cpp:436-440`
**Normative:** `01_LANGUAGE_SPEC.md:73-102,198,485`; `SCOPE.md:388-389`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:36`.
**Evidence:** `trait`, `impl`, `struct`, `enum`, and `const` are all rejected as unsupported top-level items; only top-level functions exist. `use` visibility and item tables in `package.cpp:230-238,344-395` also recognize only functions, despite the spec allowing public functions, consts, structs, enums, and traits. Method resolution/coherence is therefore entirely missing.
**Correction:** Implement the bridge-required trait/impl syntax, trait resolution, coherence and associated-method rules, plus the remaining Tier A name/type/inference surface; extend item tables and visibility checks beyond functions.
**Acceptance:** Trait declaration/implementation, inherent vs trait method resolution, ambiguity/conflict diagnostics, receiver rules, and public/private item imports all have positive and negative fixtures.

### R3 — The normative cast matrix is largely unimplemented
`src/sema/analyzer.cpp:524-548`; `src/frontend/parser.cpp:909`
**Normative:** `01_LANGUAGE_SPEC.md:398-427,538`; `SCOPE.md:385`.
**Evidence:** Only `i32`/`bool` values are accepted, and only `bool`/`i32` targets exist. Integer widths/signedness, `f32`/`f64`, `char`, function-pointer, and raw-pointer casts are absent; the only negative cast test uses `1 as f64 as i32`, which is rejected by the parser as an unsupported type rather than exercising cast semantics.
**Correction:** Implement every §10 conversion with correct typed HIR/MIR/SSA/LLVM and evaluator behavior, including unsafe gating for pointer casts and the specified no-trap/scalar-value rules. Remove the non-normative bool conversions per F6.
**Acceptance:** The §19 cast matrix has positive and negative fixtures for every width/signedness, boundary values, narrowing, sign changes, floating-point, char, function pointers, and unsafe pointer cases; evaluator and native results agree.

### R4 — Bundled modules and reserved module paths are absent
`src/frontend/package.cpp:124-144`
**Normative:** `01_LANGUAGE_SPEC.md:479-480,498-506`; `SCOPE.md:383-384`.
**Evidence:** Every import is resolved to a file under `--module-root`; there is no bundled-module table and no check preventing a package from defining `core`, `alloc`, `io`, `fmt`, or `math`. `core`/`alloc` facilities required by the spec cannot be imported.
**Correction:** Add the fixed bundled-module map, resolve bundled imports without `--module-root`, implement the required public items, and reject user modules that redefine or shadow reserved bundled paths.
**Acceptance:** `use core::Result;` resolves without `--module-root`; attempts to define `core`/`alloc`/`io`/`fmt`/`math` are rejected; bundled item visibility and import collision rules match §14.

### R5 — Bridge gate fixtures and evidence are incomplete
`tests/bridge/bridge_contract_test.sh` (14 checks); `reports/bridge/REVIEW_REQUEST.md`; `reports/bridge/checks.tsv`
**Normative:** `SCOPE.md:390-400`; `01_LANGUAGE_SPEC.md:543,547`; `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:218`.
**Evidence:** The bridge contract covers only basic import, private, qualified, cycle, missing-module, and cast smoke cases. It has no fixtures for root module headers, duplicate identities, import/declaration collisions, nested-block or cast-operand calls, alias conflicts, module-only imports, header mismatch diagnostics, JSON/warning spans, evaluator/lowering agreement, or the module/cast conformance matrices. `REVIEW_REQUEST.md` claims 62/62 checks while `checks.tsv` contains 61 checks; the 14 bridge checks are not a substitute for the required matrix.
**Correction:** Add positive/negative/diagnostic/evaluator/lowering fixtures for every matrix row and every defect above, run them across all supported configurations, and record exact counts and logs. Include regression tests for F1–F5.
**Acceptance:** Every F1–F8 and R1–R4 item has a reproducing test; the bridge suite covers the §19 module and cast matrices; all configurations pass; reported counts match the artifacts.

## Minor findings

- **F9 — Mangled symbol collisions between legal module paths** — `src/frontend/package.cpp:150-165`. `sanitizeModule` maps `::` to `__`, so modules `a::b` and `a__b` both produce `a__b__c`; importing both functions gives `E0202 duplicate declaration` at `mangle.lang:2:4` for distinct modules. Use a collision-free encoding (for example length-prefixed segments) or detect and diagnose the collision rather than rejecting valid code. Acceptance: both modules compile and their functions emit distinct symbols.
- **F10 — Module traversal is source-order, not lexicographic** — `src/frontend/package.cpp:124-144`. Imports are loaded in `use` declaration order; `01_LANGUAGE_SPEC.md:481` requires deterministic depth-first traversal in lexicographic import-path order for diagnostics and build inputs. Sort the prefixes before loading/recording sources. Acceptance: reversing the source order of two imports yields identical module source/diagnostic order.
- **F11 — Reserved type names are accepted as module components and aliases** — `src/frontend/parser.cpp:354-368,383-390` (reserved checks only at `:466,:535,:703`). `module mods::i32;` and `use ... as i32;` pass `check`, contrary to `01_LANGUAGE_SPEC.md:31`. Validate every module-path segment and alias with `isReservedName`. Acceptance: both forms are rejected with a stable syntax/name diagnostic.
- **F12 — `--module-root` is absent from help** — `src/driver/main.cpp:90-98`; option is parsed at `:567` and specified by `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:44`. Add it to command help. Acceptance: `langc --help` and `check --help` document the option.
- **F13 — Module errors cascade into unrelated `E0201`s** — `src/frontend/package.cpp:140-144,367-373`. An unresolved module or header mismatch produces `E0204` and then an `E0201 unknown imported item` for the same `use`. Suppress dependent item-resolution diagnostics after a failed module load. Acceptance: one primary module diagnostic per failing import; no cascading `E0201`.
- **F14 — `use` is accepted after items** — `src/frontend/parser.cpp:397-455`; grammar is `{use}` before `{item}` (`01_LANGUAGE_SPEC.md:65-66`). A `use` after a function definition passes `check`. Reject it during parsing. Acceptance: use-before-items works; use-after-item is `E0101`.
- **F15 — SSA verifier does not validate cast payload consistency** — `src/ssa/ssa.cpp:327-332`; `src/llvm/llvm_ir.cpp:107`. The verifier checks only that operand/result are `i32`/`bool`; it never checks `cast_source == type_of(lhs)` or `cast_target == inst.type`, although LLVM emission selects identity/`zext`/`icmp` from `cast_source`. Validate both fields and their allowed pairing in MIR/SSA verification. Acceptance: a deliberately inconsistent cast instruction is rejected; valid casts still pass.

## Gate assessment

The increment’s basic happy paths work, but the bridge gate is not met. The implementation rejects valid module programs (F1, F2, F5), accepts and misresolves invalid ones (F3, F4, F6), emits incorrect module diagnostics (F7), and still lacks CTFE, traits/coherence, the normative cast matrix, bundled modules, and the required fixture coverage (R1–R5). No owner decision is needed for these ordinary defects; F6 would require an explicit owner/spec decision only if bool casts are intended as a language extension.

**Report not written:** the reviewer role is read-only and must not write into the repository. The implementer should save this result as `reports/bridge/REVIEW_ROUND_1.md`.
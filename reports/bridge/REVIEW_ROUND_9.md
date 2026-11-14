I'll start by verifying the diff identity and reading the scope documents.MILESTONE: BRIDGE-R9
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 3
FINDINGS: F9-1, F9-2, F9-3
EVIDENCE: reports/bridge/Bridge.diff + diff.sha256 (34805632f195ac74c47780fef351db72797321afdb473b04c9b18d834b10f11e), checks.tsv 61/61, test_counts.tsv 9×15/15, run_checks.out, FIXES_ROUND_7.md, FIXES_ROUND_8.md, REVIEW_ROUND_7.md, REVIEW_ROUND_8.md

Verified independently (rebuilt Debug, 0 warnings; contract 76/76 rc 0; ctest 15/15):
- Diff identity: staged diff hash == Bridge.diff hash == recorded hash, 314263 B.
- R8-1 fixed: all six overflow spellings (`-(-2147483648)`, `-(-2147483648i32)`, `-A`, `0 - A`, `-(-(-2147483648))`, `-(-0x80000000)`) → rc 1, exactly one E0305, no cascade. `!`/`~` path is blocked at parse (E0701), so the special case cannot misfire. Runtime trap unchanged (rc 132, E0801).
- R8-2 fixed: four spellings → `run` rc 3 with 0-byte stderr; parenthesised forms also rc 3.
- F1–F4 and R7-1/R7-2/R7-3 still fixed (single `common` symbol in IR, single diagnostics, declared-root `module app` self-import works, initializer-shadow = 2).

FINDINGS:

F9-1 (MINOR) — const `if` untaken branch is never analysed.
- file:line: src/sema/analyzer.cpp:335-348 (`evalConst` `Kind::If` evaluates only the selected tail); runtime counterpart src/sema/analyzer.cpp:889-897.
- spec: spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:275 (if arm types must unify), :295-297 (§5.5 subset/type obligations; approved scope per reports/bridge/SCOPE_AMENDMENT_PROPOSAL.md).
- evidence: `const C: i32 = if true { 1 } else { true };` → `check` rc 0, empty stderr, while tests/m3/semantic_contract_test.sh:122 expects E0301 for the same expression in a body; dead `f()` and dead `1/0` also accepted rc 0 (consistent with branch selection, but no name/type check of the dead arm happens at all — e.g. `else { missing }` is likewise unchecked).
- correction: structurally check the untaken branch (names, arm unification, permitted const subset) without evaluating values.
- acceptance: `const C: i32 = if true { 1 } else { true };` → exactly one E0301, rc 1; `else { missing }` → E0201; `else { 2 }` still accepted with value 1; dead traps still not evaluated.

F9-2 (MINOR) — wrong diagnostic for a function item used as a constant.
- file:line: src/sema/analyzer.cpp:246-251 (`evalConstName` miss → E0201 "unknown constant").
- spec: 01_LANGUAGE_SPEC.md:295-297 (non-constant operation ⇒ E0305); the name is known, so "unknown" is false.
- evidence: `fn f() -> i32 { return 1; } const R: i32 = f;` → `E0201: unknown constant `f`` (rc 1).
- correction: if the name resolves to a function, emit E0305 ("function items are not allowed in constants"); keep E0201 for genuinely unresolved names.
- acceptance: that fixture yields exactly one E0305 mentioning `f`, rc 1; `const R: i32 = nope;` still E0201.

F9-3 (MINOR) — loader `visiting` set leaks on failure paths, fabricating a "module cycle".
- file:line: src/frontend/package.cpp:155-160, :165 (early returns after bundled reject / duplicate identity / header mismatch without `visiting.erase(key)`); normal paths erase at :120, :130, :139, :229, :231; single package-wide `cycle_reported_` at :52.
- spec: 01_LANGUAGE_SPEC.md:475-479 (§14.1 — missing file, header mismatch, cycles are distinct errors; deterministic module graph).
- evidence: code-read finding (not reproduced): in a package where A and B both import C and C declares a mismatched header, C's failure leaves `visiting` populated, so B's import of C reports `E0204 module cycle through <key>` instead of the header-mismatch error.
- correction: erase on every return path (scope guard), not only on success.
- acceptance: the A/B/C fixture emits exactly one header-mismatch E0204 and no "module cycle" message; `tests/bridge/bridge_contract_test.sh` cycle/missing-module cases unchanged.

Not findings: if-without-else in const is rejected at parse (E0701); `module core;` gives one clean E0204; `use m::p::sub;` gives E0201; diamond loads once.

Skipped: did not fuzz malformed headers/imports beyond the listed probes; F9-3 relies on code reading, not a live repro. Risk if PASSed as-is: ill-typed dead `if` arms in constants are silently accepted.
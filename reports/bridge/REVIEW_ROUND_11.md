MILESTONE: BRIDGE-R11
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 2
FINDINGS: F11-1 `src/sema/analyzer.cpp:164-166`; F11-2 `reports/bridge/run_checks.out:1`
EVIDENCE: `reports/bridge/Bridge.diff` + `diff.sha256` (`032e999669bd0c0974fa14d9b8efaba856975e81cc8696c6d4fdba68fe8b2de1`), fresh `checks.tsv` 61/61, `test_counts.tsv` 9×15/15, logs 12:32, independent rebuild ctest 15/15 + contract 99/99, probes under `/tmp/agents/r11/probes`.

## F11-1 (MINOR) — silent `constExprType` depth cap leaves deep unselected const-`if` branches unchecked

**Spec/acceptance:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:295` — “The condition/scrutinee and only the selected branch/arm are evaluated. Every component must itself be a constant expression.” `01_LANGUAGE_SPEC.md:297` — non-constant components are errors. `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:152` — resource limits produce E0703. `reports/bridge/REVIEW_REQUEST.md:8` — unselected const-`if` branch must be structurally checked for names and arm type without evaluating values (E0301/E0201/E0305).

**Defect:** `src/sema/analyzer.cpp:164-166` returns `TypeKind::Error` when `depth > 128` without emitting any diagnostic or setting `const_limit_hit_`. The unselected branch is typed at `src/sema/analyzer.cpp:520-526`; the resulting `Error` also suppresses the arm-mismatch check at `src/sema/analyzer.cpp:527-533`. Anything beyond depth 128 in a dead branch is silently accepted.

**Reproduction (staged tree, `/tmp/agents/r11/build/langc`):**
- 208-byte file: `const C: i32 = if true { 1 } else { ` + 130×`-` + `missing };` → `check` rc 0, empty stderr. Same with 140 nested blocks containing `missing` → rc 0.
- Flat chain: dead `missing + 1`×n → n=118..125: rc 1, exactly one E0201; n=126..140: rc 0, zero diagnostics.
- Arm mismatch: `const C: bool = if true { true } else { 1 + 1×140 };` → rc 0; shallow version → exactly one E0301.
- Dead call: `else { f() + 1×140 }` → rc 0.
- Live asymmetry: `const C: i32 = missing + 1×140;` → exactly one E0703, because `evalConst` diagnoses the limit at `src/sema/analyzer.cpp:447-449`.

**Correction:** at `src/sema/analyzer.cpp:164-166`, either complete the structural walk without an arbitrary depth cutoff, or retain a documented guard but emit E0703 (mirroring `evalConst`) and poison the check; never return `Error` silently. Add contract fixtures for deep dead unknown name, deep dead arm mismatch and deep dead call.

**Acceptance:** all three deep probes are rejected with exactly one diagnostic (E0201/E0301/E0305 if reached, E0703 if the documented cap applies), never rc 0; 99/99 contract and 61/61 gate remain PASS; selected values are unaffected.

## F11-2 (MINOR, evidence) — stale `run_checks.out` cited as fresh

`reports/bridge/run_checks.out:1` has mtime `11:32:16`, predating `src/sema/analyzer.cpp` (`12:20:23`) and `tests/bridge/bridge_contract_test.sh` (`12:20:27`); it is cited as round-10 evidence at `reports/bridge/FIXES_ROUND_10.md:25`. The fresh authoritative artifacts are `checks.tsv`/`logs` (12:32:06), which I independently corroborated. Regenerate `run_checks.out` from the final gate, or remove the citation; no code change.

## Verified good (no additional findings)

- **Diff identity:** staged diff excluding `Bridge.diff`/`diff.sha256` is 342539 bytes, sha256 `032e9996…`; equals `Bridge.diff` and `diff.sha256`; 109 staged paths, 0 unstaged/untracked; applying `Bridge.diff` to a clean HEAD archive reproduces all 108 covered files byte-identically.
- **Independent build:** fresh Debug/Ninja build, 0 warnings; ctest 15/15; bridge contract 99/99.
- **F10-1:** all four min spellings (`-2147483648`, `-0x80000000`, `-2_147_483_648`, `-2147483648i32`) in a dead branch with selected value 3 → `run` rc 3, empty stderr; positive `2147483648`/`0x80000000` → exactly one E0305; live min check rc 0.
- **Prior fixes:** shallow F9-1 gives E0301/E0201/E0305; F9-2 function item gives one E0305 live and dead; F9-3 loader early returns erase `visiting` (`src/frontend/package.cpp:120,130,139,153,159,231,233`; header-mismatch path continues to erase); R7/R8 probes (`-(-2147483648)`, `-2147483648 % -1`, `-A`) each give one E0305.

F11-1 is diagnostics-only in the tested cases (no wrong-value path observed), but it is a direct false accept against the approved F9-1/spec requirement and needs a fresh review round after the fix. No repository files were modified.

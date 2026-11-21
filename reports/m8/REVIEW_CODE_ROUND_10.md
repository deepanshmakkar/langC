MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 2
FINDINGS: F1 (MAJOR) `src/ssa/typed.cpp:1366-1375`; F2 (MINOR) `src/ssa/typed.cpp:1063-1065`; F3 (MINOR) `reports/m8/FIXES_CODE_ROUND_10.md:36-37` vs `tests/unit/ssa_ir_test.cpp:2105-2113`
EVIDENCE: `reports/m8/M8.diff` (hash verified); probes/mutations and check counts below.

Integrity confirmed: `sha256sum -c reports/m8/M8.diff.sha256` → OK; `sha256sum reports/m8/M8.diff` = `git diff HEAD -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/M8.diff.sha256' | sha256sum` = `2a8b4d0f4e5dcd6f2e8d4a0ae1855298de744ef55414e0fca845b58e0f09926d`. No repository files were written; scratch was under `/home/debianuser` (ephemeral mount, rebuilt per call).

**F1 (MAJOR) — `element.addr` on a `fatref.data` result bypasses carrier length.**
- Where: `src/ssa/typed.cpp:1366-1375` accepts any `ptr<T,q>` base with a matching `BoundsProof`; the carrier and `proof->length == fat_carriers[carrier].length` checks exist only in the `SliceElementAddr` branch (`src/ssa/typed.cpp:963-968`). `produced_carrier` (`src/ssa/typed.cpp:1028-1035`) tracks only FatrefMake/FatrefLoad/SliceFromArray/StringLiteral, not FatrefData, so projections are invisible to the carrier identity check.
- Spec: `03_IR_AND_OPTIMIZATION_SPEC.md:120` (`element.addr` is pointer-to-fixed-array), `:121` (slice element addresses use the carrier-bound proof and preserve carrier provenance), `:125` (`fatref.data` does not extend/change the carrier region).
- Evidence: probe accepted by pristine sources — carrier length `Iconst 1`, `fatref.data` on it, `BoundsCheck` length `Iconst 1000`, index 999, `ElementAddr proof 0/base_token 7`, byte `Store` → `PROBE element_on_slice_data: ACCEPTED` (suite rc 0). This is an accepted OOB store, and it is *not* the owner's source-extent gap: the carrier length is known metadata and is already enforced for `slice.element.addr`.
- Required fix: either reject `ElementAddr` when operand 0 is produced by `FatrefData`/`SliceElementAddr`, or extend `produced_carrier` to projection results and apply the `SliceElementAddr` carrier/length agreement to `ElementAddr`; add a negative fixture with a clear diagnostic (e.g. `"SSA element address carrier mismatch"`). If permissive semantics is intended, record it as an explicit §8 producer invariant instead (and note `03:120` is then contradicted).
- Acceptance: the probe is rejected with the intended diagnostic; deleting the new check turns the suite red; existing `element.addr` fixtures (`tests/unit/ssa_ir_test.cpp:242`, `:2066`) still pass.

**F2 (MINOR) — two-result checked instructions never validate `inst.type`.**
- Where: the central rule is gated on `hasOneResult` (`src/ssa/typed.cpp:1063-1065`); `InegChecked` (`:1107`), `Iadd/Isub/Imul/Uadd/Usub/UmulChecked` (`:1114-1126`), `Sdiv/Srem/Udiv/UremChecked` (`:1151-1160`) and `Shl/Ashr/LshrCheckedCount` (`:1162-1170`) check `require_result(0, operand_type(0))` instead of `*inst.type`.
- Spec: `03:75` (checked op returns `(value, valid_bool)` with the declared value type) and `03:225` (verifier rejects type mismatch).
- Evidence: `IaddChecked` with `inst.type = ptr<u8>`, i32 operands/results and an Overflow guard → `PROBE checked_inst_type_lie: ACCEPTED`. Value-level safety is preserved (`type_of(results[0])` is authoritative), but the instruction metadata may lie to passes that read `Instruction::type`.
- Required fix: compare `results[0]` to `*inst.type` for every instruction with results (broaden the central check) or add `require_result(0, *inst.type)` to the four groups; add a fixture.
- Acceptance: the probe is rejected (`"SSA result type mismatch"`); removing the check turns the suite red; all existing checked-op fixtures still pass.

**F3 (MINOR) — m3 claim still does not match the fixture.**
- `reports/m8/FIXES_CODE_ROUND_10.md:36-37` says carrier length is `Iconst 1`; `tests/unit/ssa_ir_test.cpp:2105-2113` uses `fn.parameters[2].value`. Index/bound (`999`/`1000`) are now correct.
- Evidence: source read; the fixture still rejects with `"proof length mismatch"` because the proof length is `Iconst 1000` and the carrier length is a runtime parameter. The m3 defect is therefore evidence accuracy, not a lost check.
- Required fix: correct the report to “carrier length = runtime parameter”, or make the fixture use `Iconst 1` as the carrier length (keep the `1000` proof length).
- Acceptance: report matches source; removing the length check still turns the suite red on this fixture.

**Verified fixed (this round)**
- C1: probe P1 (`SliceElementAddr` `ptr<u8>` result declared `ptr<u64>` + `Store`) → pristine `REJECTED: SSA result type mismatch`; with the central check removed (Ma) the probe is **ACCEPTED** and the suite aborts at `null_pointee_stack_addr` (`no throw ... expected result type mismatch`), rc 134. The `result_type_confusion` fixture itself is shadowed by that earlier abort, but P1 replicates its shape plus the store, so the check is genuinely pinned.
- M1: `FatrefData` on a fatref parameter → `REJECTED: SSA fat-reference component extraction malformed` (`src/ssa/typed.cpp:1690-1703`); disabling `carrier_identity` (Mb) accepts it and the suite aborts at `slice_operand_carrier_mismatch`, rc 134. §8 entry present (`reports/m8/BLOCKER_DESIGN.md:433-436`).
- m1: GlobalAddr + `Iconst` string accepted; GlobalAddr + parameter length rejected `SSA string literal malformed`; removing the `Iconst` operand check (Mc) accepts it and the suite aborts at `string_non_constant_length_with_global`, rc 134.
- m2: null-pointee `stack.addr` and `ptr.reinterpret.unsafe`-to-`ptr<u8>` are rejected at definition with `SSA result type mismatch`; under Ma the reinterpret probe fails at the operand-pointee clause (`SSA pointer reinterpret malformed`), so the corrected “defence in depth” wording is accurate. Null-pointee parameters are rejected by the parameter check.
- Extras: carrier element mismatch rejected (`src/ssa/typed.cpp:983`); fatref phis impossible (`:611-613`); positive controls accepted.

**Evidence run**: pristine suite rc 0 (clang++ 19.1.7, `-std=c++20 -O0 -g0 -UNDEBUG -Iinclude`, typed.cpp + provenance.cpp + test TU); probes P1-P11; mutations Ma/Mb/Mc with suite rc 134 at the named fixtures; `reports/m8/checks.tsv` 79 lines (77 rc 0, 1 rc 2), `reports/m8/test_counts.tsv` 9×`19/19`, 80 log files. The nine-configuration matrix was not independently rerun (single-config probes only).

Owner decision unchanged: `reports/m8/OWNER_BLOCKER_ROUND_7.md` (slice/string source extents) is still open and not waived; it must be resolved before M8 can claim R6-3 and be committed. Also noted: `run_checks.sh`'s `diff-check` only runs `git diff --cached --check` (staged whitespace), not the reviewed-diff hash comparison — the hash was verified separately here.

Skipped: full 9-config rebuild and fuzz/e2e rerun; relied on single-config pristine/mutation builds and the recorded evidence files. Risk: F1 is reachable only from malformed typed IR (no lowering emits it today), but the verifier is the gate that is supposed to reject exactly that.
MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 4  MINOR: 1
FINDINGS: R8-01, R8-02, R8-03, R8-06, R8-07, R8-08, R8-09
EVIDENCE: `reports/m8/M8.diff`, `reports/m8/checks.tsv`, `reports/m8/run_checks.out`, `reports/m8/test_counts.tsv`, `reports/m8/REVIEW_ROUND_9.md`, targeted probes against staged `src/ssa/typed.cpp`

**Identity (PASS):** staged diff excluding `reports/m8/M8.diff` and `reports/m8/diff.sha256` is 423753 bytes, sha256 `e6fb1c3a12806a11779de79f3c72e9a3d77e0065e21312a26e5842ba6fa9ca49`, byte-identical to `reports/m8/M8.diff`; 110 staged files, 0 unstaged/untracked; base `36e4df34f662`. No repo edits made.

**Gate evidence (not rerun per instruction):** `checks.tsv` 78/78 PASS; `run_checks.out` 0 failures; `test_counts.tsv` 9 configurations × 19/19; binary exits 0. Timestamps are coherent (`src/ssa/typed.cpp` 14:53:44, `build/debug/langc_ssa_ir_tests` 15:02:19, `run_checks.out` 15:17:55).

### Findings

**CRITICAL R8-01 — descriptor invalidation still bypassable by raw byte store.**
`src/ssa/typed.cpp:1370-1379` (`Store`) does not invalidate descriptor state; `src/ssa/typed.cpp:977-1038` clears only on memcpy/memmove/memset/calls. `PtrReinterpretUnsafe` is `Effect::None` (`src/ssa/typed.cpp:132-136`), so reinterpret `*FatRef<i32>`→`*u8` + `Store u8` leaves `(slot,carrier)` live; the following `fatref.load` is accepted. Probe: `desc_raw_store_alias_load ACCEPT` (expected REJECT). Spec 03:128-130 requires rejection of raw byte writes without proven metadata preservation. A6/A6b/A7, unknown calls, and reinterpret+memcpy now reject, but the raw-store path remains. Fix: conservatively invalidate descriptor state on any potentially aliasing `Store`, or require a proven non-alias proof. Acceptance: raw-store probe rejects; existing A4/A5/A6/A7 probes still reject.

**CRITICAL R8-02 — enum payload has no matching `enum.make`/`enum.tag` proof; normative result form rejected.**
`src/ssa/typed.cpp:867-903` requires every proof guard to be `GuardKind::Bounds`; `src/ssa/typed.cpp:1485-1512` checks `proof.variant == inst.variant` but never ties the proof to an `enum.make`/`enum.tag` for that SSA value. Probes: `enum_payload_no_make_variant1 ACCEPT`, `enum_make0_payload1_type_confusion ACCEPT` (both expected REJECT). Also `src/ssa/typed.cpp:1500-1504` compares the payload result directly to the field type, so the spec-form pointer-to-payload result is rejected (`enum_payload_pointer_result_form REJECT`, `SSA enum.payload malformed or missing variant proof`). Spec 03:62,71,114-116. Fix: record/verify the enum SSA value and dominating matching-variant make/tag; make the result a pointer to the field; unit payload yields no result. Acceptance: no-make/wrong-variant reject; valid matching make+pointer-payload verifies.

**MAJOR R8-03 — aggregate copy/move ownership/overlap unverified; unit-field `extractvalue` shape wrong.**
`src/ssa/typed.cpp:1430-1438` accepts `AggregateCopy/Move` with identical source/destination (probe `aggregate_copy_self_overlap ACCEPT`) and checks no freshness, ownership, or overlap; spec 03:41 and §6 require rejection. `src/ssa/typed.cpp:1467-1474` unconditionally requires `extractvalue` to have a result, so a unit-field extract with no result is rejected (`extractvalue_unit_no_result REJECT`, `SSA extract.value malformed`) while a unit-field extract with an i32 result is accepted; spec 03:207 says unit-field extract yields no SSA value. Operand-count fixes for `enum.tag`, `insertvalue`, `enum.make`, and unit payload now pass. Fix: enforce copy vs move, destination freshness, source/destination non-overlap; allow no result for unit fields and reject a result. Acceptance: overlap/move-from-destination reject; unit-field extract with no result verifies.

**MAJOR R8-06 — `constructSsa`/`renameValues` are not spec-§10 renaming.**
`src/ssa/typed.cpp:1660-1694` skips every definition block entirely, so a use after a redefinition in the same block remains stale. Probe: `seq_construct operand_block1=0 expected=2 STALE`. `src/ssa/typed.cpp:1904-1960` (`renameValues`) takes `const Function&` and returns only `(block,name)` pairs; it never rewrites values/operands (`rename_values defs=1 values_after=2 operands_after=0`). Spec 03 §10 requires dom-tree renaming including loops/irreducible CFG and edge-specific inputs. Fix: per-block renaming with definition stacks, use rewriting inside definition blocks, edge-specific phi inputs; either make `renameValues` produce/apply values or document it as analysis-only (and stop claiming it supplies definitions). Acceptance: sequential/diamond/loop stale-use tests produce no stale operand.

**MAJOR R8-07 — valid aggregate sret and FatRef returns rejected.**
`src/ssa/typed.cpp:1863-1866` rejects a call with no direct result unless the result is Unit/Never, so a valid aggregate/FatRef sret call fails `SSA call result missing` (probe `sret_aggregate_call_valid REJECT`), despite the sret check at `:1838`. `src/ssa/typed.cpp:779-783` permits no-value `Ret` only for Unit/Aggregate, so a FatRef-returning function fails `SSA missing return value` (probe). FIXES_ROUND_9 claims both are representable. Fix: allow aggregate/FatRef results through the hidden sret with no direct SSA result, and define/verify the FatRef return representation. Acceptance: aggregate sret call and FatRef-return function verify; scalar sret still rejects.

**MAJOR R8-08 — test evidence does not meet the M8 gate.**
`tests/unit/ssa_ir_test.cpp` remains 19 groups. `testRemainingOpcodeFamilies` (`tests/unit/ssa_ir_test.cpp:477-595`) forces `MayTrap` on unsafe ops and asserts a throw, so the failure can come from effect mismatch rather than the family check; there are no tests for enum payload proof/make agreement, aggregate copy overlap, sret/FatRef returns, `constructSsa`/`renameValues`, or raw-store descriptor invalidation. Spec 08 M8 requires per-family type/operand/effect tests and injected invalid-state tests. Fix: add isolated positive/negative tests for those paths.

**MINOR R8-09 — documentation/ledger mismatch.**
`reports/m8/M8_IMPLEMENTATION.md:39` still states “`renameValues` supplies versioned analysis definitions”; `src/ssa/typed.cpp:1904-1960` is metadata-only. `PROJECT_LEDGER.md:92` cites `reports/m8/REVIEW_ROUND_6.md`, which does not exist (reports has rounds 1-5 and 7-9). Fix the claim and the evidence path.

### Prior findings re-checked
- **R8-04 PASS:** `join_reachable_store_unreachable_pred ACCEPT`; `join_no_store_unreachable_pred REJECT (SSA fatref.load malformed, uninitialized, or type-mismatched descriptor)`.
- **R8-05 PASS (regression spot check):** dead 2-cycle `dominatorsOf` returns without recursion failure (`dead_cycle dominators=0`); round-9 independent PASS stands for the cross-component case.

Skipped the full 9-config gate/full ctest as instructed; relied on committed `reports/m8` evidence. Residual risk: raw-pointer aliasing is broader than the one probe, and enum proof generation may need an owner-level design decision if the proof model is to represent enum identity.
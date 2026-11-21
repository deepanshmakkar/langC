MILESTONE: M8
VERDICT: OWNER_BLOCKER
CRITICAL: 3  MAJOR: 1  MINOR: 4

**Owner decision (genuine):** `reports/m8/OWNER_BLOCKER_ROUND_7.md` is correct that typed IR cannot prove object extents. `include/langc/ssa/typed_ir.h` has no array kind, no allocation-size table, no global symbol table (only `StackAddr.allocation`, `GlobalAddr` symbol ids), and `FatCarrier` carries no source extent. `slice.from.array` therefore cannot prove `N * sizeof(T)` and `string.literal` cannot prove the `.rodata` symbol size. This is a scope/model choice (extend typed IR vs trusted-lowering contract), not a reviewer-invented requirement. The implemented `Iconst` and `global.addr` checks are real but only prove shape, not extent.

The CRITICAL/MAJOR findings below are ordinary code defects, not owner decisions, and must also be fixed before PASS.

FINDINGS

**M8-R7-1 [CRITICAL] Write ops accept `*const` destinations.**
`src/ssa/typed.cpp:1377-1387` (`Store`), `1398-1404` (`Memset`), `1388-1397` (`Memcpy`/`Memmove`), `1440-1453` (`AggregateMake`), `1455-1499` (`AggregateCopy`/`Move`), `1500-1531` (`EnumMake`), `1533-1543` (`InsertValue`), `1627-1642` (`FatrefStore`) never check `mutable_qualifier` on the destination. Spec: 03:104-105, 03:207/211. Evidence: probe `PROBE_STORE_THROUGH_CONST: ACCEPTED (store through *const i32)` and `PROBE_MEMSET_THROUGH_CONST: ACCEPTED`. Correction: require a mutable destination for every write (including the descriptor slot in `FatrefStore`). Acceptance: negative fixtures for each write op through `*const` must be rejected; mutation removing the check turns them red.

**M8-R7-2 [CRITICAL] `field.addr`/`element.addr` strengthen constness.**
`src/ssa/typed.cpp:1321-1331` checks the field type but not `field_result.mutable_qualifier == base.mutable_qualifier`; `1333-1341` checks the element pointee but not the qualifier. Spec: 03:105, 04:175. Evidence: `PROBE_FIELD_CONST_TO_MUT: ACCEPTED (*const struct -> *mut field + store)` and `PROBE_ELEMENT_CONST_TO_MUT: ACCEPTED (*const T -> *mut T + store)`. Correction: preserve the base qualifier exactly (or at most mut→const). Acceptance: `*const` base to `*mut` field/element rejected; `*mut`→`*mut` accepted; mutation red.

**M8-R7-3 [CRITICAL] FatRef projections trust the carrier, not the operand FatRef.**
`src/ssa/typed.cpp:1643-1655` (`FatrefData`) requires only `operands[0].kind == FatRef`; `1342-1352` (`SliceElementAddr`) likewise does not compare the operand FatRef type to `carrier->element`/`carrier->mutable_reference`. Spec: 03:121, 03:128, 04:175. Evidence: `PROBE_FATREF_DATA_MISMATCH: ACCEPTED (fatref.data from &mut [u64] as &mut [i32])`; `PROBE_FATREF_DATA_SHARED_TO_MUT: ACCEPTED (&[i32] -> *mut i32 + store)`. Correction: require `sameType(type_of(operands[0]), *fat_reference(carrier->element, carrier->mutable_reference))` in both ops. Acceptance: cross-element and shared→mutable probes rejected; matching positive accepted; mutation red.

**M8-R7-4 [MAJOR] Type-less Unknown refinement still launders joined enum types.**
`src/ssa/provenance.cpp:1174-1186` uses `type_matches = !prior.enum_type || sameType(...)`, so a type-less Unknown is refined, contradicting the comment at `116-132` and the round-7 claim. `joinStates`/`joinedType` (`592-603`, `116-132`) produce a type-less Unknown when joined branches wrote different enum types. Spec: 03:116, 03:124, 03:214-215. Evidence: `PROBE_SAME_KEY_JOIN: ACCEPTED` (E1/E2 same layout) and `PROBE_JOIN_LAUNDER: ACCEPTED` (E1 size 8, E2 size 16). Correction: distinguish “no type fact” from “type conflict” (e.g. a conflict/taint flag set by joins of differing enum types) and refuse refinement when conflicted; do not blanket-ban type-less refinement because M8D-4 (`PROBE_FRESH_TAG: ACCEPTED`) legitimately refines after an opaque clobber. Acceptance: both join probes rejected; external/fresh-tag positive still accepted; mutation of the conflict guard red.

**M8-R7-5 [MINOR] `ptr.offset.unsafe` changes pointer qualifier.**
`src/ssa/typed.cpp:1354-1362` checks the pointee but not the pointee qualifier. Spec: 03:131, 03:105. Evidence: `PROBE_OFFSET_CONST_TO_MUT: ACCEPTED`. Correction: preserve `mutable_qualifier` or explicitly document that offset may change q. Acceptance: probe rejected or documented; mutation red. (Lower severity because unsafe code can already use `ptr.reinterpret.unsafe`.)

**M8-R7-6 [MINOR] `descriptor_load_slot_type` does not pin the FatrefLoad slot-type check.**
`tests/unit/ssa_ir_test.cpp:1980-2005`; check at `src/ssa/typed.cpp:1623`. Mutation replacing the slot `sameType` with `true` leaves the suite green (rc 0); the fixture still fails on the carrier element mismatch. Correction: add a fixture isolating the slot pin, or remove the redundant check and withdraw the `FIXES_CODE_ROUND_7.md` claim. Acceptance: mutation turns a fixture red, or claim withdrawn. This is the residual of R6-4.

**M8-R7-7 [MINOR] New slice/string shape checks are unpinned.**
`src/ssa/typed.cpp:1665` (`slice.from.array` Iconst) and `1685` (`string.literal` global.addr); fixtures `tests/unit/ssa_ir_test.cpp:1677-1725` only mutate the result type/`is_string`. Mutations removing either check leave the suite green (rc 0). Correction: add negative fixtures using a non-Iconst length and non-`global.addr` data. Acceptance: both mutations turn fixtures red.

**M8-R7-8 [MINOR] `ptr.reinterpret.unsafe` diagnostic/well-formedness.**
`src/ssa/typed.cpp:1228-1232` reuses “SSA pointer qualification malformed” and does not require a non-null result pointee or explicitly restrict sized/unit pointees. Spec: 03:104-105, 03:110-112. Evidence: inspection; all current `Type::Kind`s are sized, so no reachable unsoundness. Correction: distinct diagnostic and `pointee` check; document sized-only. Acceptance: malformed pointee rejected and diagnostic test updated.

R6 STATUS

- **R6-1:** `ptr.qualify`/`ref.to.raw` are fixed (probes rejected), but the broader constness class remains broken by R7-1/R7-2/R7-3/R7-5.
- **R6-2:** Type/variant guard check is effective (mutation M1 red; payload-location message mutation M2 red), but R7-4 is a residual join-laundering hole.
- **R6-3:** Implemented `Iconst`/`global.addr` checks are present; extent proof is genuinely owner-blocked and the new checks are unpinned (R7-7). `GlobalAddr` itself still accepts any operand, not a validated symbol (`src/ssa/typed.cpp:1316-1319`).
- **R6-4:** Element/mutability checks exist globally (`src/ssa/typed.cpp:971-985`), but the claimed fixture does not pin the slot check (R7-6).
- **R6-5:** Resolved. `reports/m8/checks.tsv` has 78 rows, all PASS; all 78 `reports/m8/logs/<check>.log` files exist; `test_counts.tsv` has 9 configurations at 19/19; `run_checks.sh` regenerates both; binary/source and table mtimes are consistent; `M8.diff` SHA-256 matches `M8.diff.sha256`; base `36e4df34f662`. No stale/drifted rows found.

EVIDENCE

- Probes compiled against `build/debug` libraries; mutation suite run in `/dev/shm` scratch: M1 rc 134 (`Assertion 'threw' failed`, `tests/unit/ssa_ir_test.cpp:104`), M2 rc 134 (`expected 'does not match the payload location', got 'SSA enum.payload lacks a definite matching variant'`), M3/M4/M5 rc 0 (suite green).
- Read-only limitation: the full clean gate was not rerun because the repository is read-only for this reviewer; gate logs were verified by inspection and the existing `langc_ssa_ir_tests` binary passes 19/19. No repository files were modified.
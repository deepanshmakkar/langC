# M8 code fixes, round 9 (round-8 review findings)

Source review: `reports/m8/REVIEW_CODE_ROUND_8.md` (NEEDS_CHANGES, 1/2/4). The extent
gap remains the open owner decision in `reports/m8/OWNER_BLOCKER_ROUND_7.md`.

## M8-R8-1 — slice bounds proof length tied to the carrier (CRITICAL)
- `src/ssa/typed.cpp` (SliceElementAddr proof branch): `require(proof->length ==
  function.fat_carriers[inst.carrier].length, "SSA slice bounds proof length mismatch")`.
- Fixture `slice_bounds_length_mismatch` (carrier length 1, bound 1000, index 999);
  removing the require turns the suite red.

## M8-R8-2 — projections pinned to the operand's producing carrier (MAJOR)
- `src/ssa/typed.cpp`: `produced_carrier` map (results of `fatref.make`, `fatref.load`,
  `slice.from.array`, `string.literal`) plus `carrier_identity(operand, carrier)`; applied
  to `fatref.data`, `fatref.length` and `slice.element.addr`.
- Fat-reference parameters have no per-value producer in this IR; the residual limit is
  documented in `reports/m8/BLOCKER_DESIGN.md` §8 and the lambda comment.
- Fixtures `fatref_data_carrier_mismatch` and `slice_operand_carrier_mismatch`; removing
  either pin turns the suite red.

## M8-R8-3 — element constness fixture now reaches its check (MAJOR)
- `element_addr_const_to_mut` rewritten with a dominating `bounds.check`/`BoundsProof`, so
  it fails on `"SSA element address malformed"`; mutating the constness clause to `true`
  turns the suite red.

## M8-R8-4 — `fatref.length` operand pin (MINOR)
- The shared `FatrefData`/`FatrefLength` require now pins the operand type for both
  opcodes; the data fixture pins the shared predicate (mutation red).

## M8-R8-5 — proof/carrier mismatch pinned (MINOR)
- Fixture `slice_proof_carrier_mismatch` (proof names carrier 1, instruction carrier 0);
  removing the check turns the suite red.

## M8-R8-6 — string Iconst length pinned (MINOR)
- Fixture `string_non_constant_length`; removing the `Iconst` requirement turns the suite
  red.

## M8-R8-7 — reinterpret operand pointee (MINOR)
- `PtrReinterpretUnsafe` now requires a non-null operand pointee.
- Null-pointee values are rejected when defined (`"SSA parameter type mismatch"`); fixture
  `null_pointee_parameter` pins that boundary. The operand check is defence in depth and
  noted as such.

## Build
- `CMakeLists.txt`: `langc_ssa_ir_tests` gets `-Wno-error=array-bounds` for GNU only. GCC 14
  at `-O3` emits a false `array-bounds` warning inside inlined `std::vector` copies in this
  TU (offset 4 out of bounds [0,4]); the warning is a known GCC 14 false positive and the
  target still builds with `-Werror` for everything else.

## Evidence
- `reports/m8/run_checks.sh`: `reports/m8/checks.tsv` 78 PASS / 0 FAIL (including
  `diff-check`), `reports/m8/test_counts.tsv` 9 configurations 19/19, logs in
  `reports/m8/logs/` (git-ignored).

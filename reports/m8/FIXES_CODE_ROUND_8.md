# M8 code fixes, round 8 (round-7 review findings)

Source review: `reports/m8/REVIEW_CODE_ROUND_7.md` (OWNER_BLOCKER, 3/1/4). Verdict stays
OWNER_BLOCKER only for the extent model; the code defects below are fixed.

## M8-R7-1 — writes through `*const` (CRITICAL)
- `src/ssa/typed.cpp`: new `require_write_place(index)` lambda requires the destination to
  be a `*mut` pointer; applied to `store`, `memcpy`/`memmove`, `memset`, `aggregate.make`,
  `aggregate.copy`/`aggregate.move`, `enum.make`, `insert.value`, `fatref.store`
  ("SSA write to a const-qualified place").
- Fixtures (one per write op): `store_const_destination`, `memset_const_destination`,
  `memcpy_const_destination`, `aggregate_make_const_destination`,
  `aggregate_copy_const_destination`, `aggregate_move_const_destination`,
  `enum_make_const_destination`, `insert_value_const_destination`,
  `fatref_store_const_destination`.
- Existing positive fixtures that wrote through const pointers were corrected to `*mut`
  (`testAggregateMemoryAndAddresses`, `testFatReferenceInstructions`,
  `testDescriptorProvenance` clobber/memcpy destinations, field-copy).

## M8-R7-2 — `field.addr`/`element.addr` strengthened constness (CRITICAL)
- `src/ssa/typed.cpp`: both now reject a mutable result from a const base
  (`(!result.mutable_qualifier || base.mutable_qualifier)`).
- Fixtures `field_addr_const_to_mut` and `element_addr_const_to_mut`.

## M8-R7-3 — fat-reference projections ignored the operand type (CRITICAL)
- `src/ssa/typed.cpp`: `fatref.data`, `fatref.length` and `slice.element.addr` require the
  operand fat reference to equal `fat_reference(carrier->element, carrier->mutable_reference)`.
- Fixtures `fatref_data_element_mismatch` (u64 carrier view of an i32 fat reference),
  `fatref_data_shared_to_mut` (shared operand, mutable carrier), and
  `slice_element_addr_fatref_mismatch` (with a real bounds proof so the proof check does
  not mask the type check).

## M8-R7-4 — type-less join refinement laundered enum types (MAJOR)
- `src/ssa/provenance.cpp`: `Cell` gains `type_conflict`; `joinedCell` marks it when
  contributing paths wrote different enum types; `Cell` equality includes it; guard
  refinement requires `!prior.type_conflict`. A type-less unknown is still refinable
  (fresh/external memory, M8D-4), a conflict is not.
- Fixture `enum_join_type_conflict`: same-allocation E1/E2 writes in two branches, join,
  guard as E1, payload read → rejected. Mutation removing the conflict guard accepts it.

## M8-R7-5 — `ptr.offset.unsafe` strengthened constness (MINOR)
- `src/ssa/typed.cpp`: result may weaken mut -> const, never const -> mut; fixture
  `offset_const_to_mut`.

## M8-R7-6 — slot-type check unpinned (MINOR)
- The check now has its own diagnostic ("SSA fatref.load slot type mismatch") and fixture
  `descriptor_load_slot_mutability`; mutation `sameType -> true` turns the suite red.

## M8-R7-7 — new slice/string shape checks unpinned (MINOR)
- Fixtures `slice_non_constant_length` and `string_non_global_data`; mutations removing the
  `Iconst` and `global.addr` checks turn the suite red.

## M8-R7-8 — `ptr.reinterpret.unsafe` (MINOR)
- Distinct diagnostic "SSA pointer reinterpret malformed" and a non-null result pointee
  requirement; fixture `reinterpret_missing_pointee`.

## Test helper
- `expectThrowContaining` also reports the function name and expected diagnostic when no
  exception is thrown (debug aid only).

## Evidence
- `reports/m8/run_checks.sh` regenerated `reports/m8/checks.tsv` (78 PASS, 0 FAIL,
  including `diff-check`) and `reports/m8/test_counts.tsv` (9 configurations, 19/19 each);
  logs in `reports/m8/logs/` (git-ignored, kept on disk).

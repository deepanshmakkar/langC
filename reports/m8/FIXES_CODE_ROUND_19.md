# M8 round-19 fixes

Round 18 review: `reports/m8/REVIEW_CODE_ROUND_18.md` (0 CRITICAL / 3 MAJOR / 2 MINOR).

| Finding | Fix | Fixtures / evidence |
|---|---|---|
| M8-R18-1 merged arms kept the first offset; extent order-dependent | `Origin` now carries `offset`, `offset_known`, `object_size`, `object_known`. Same-kind/id merge marks the origin **ambiguous** when both offsets are known and differ, or the object sizes differ, and clears `offset_known` when either arm's offset is unknown (diagnostic `SSA element address offset is not statically known`). | `select_known_offsets`, `global_two_offsets` (ambiguous in either arm order), `select_known_unknown_offset`; mutations: disabling the offset-ambiguity branch or the offset-known merge reddens the suite |
| M8-R18-2 provenance pass dereferenced unchecked operand pointees (SEGV) | `FieldAddr` and `PtrOffsetUnsafe` offset propagation require `type.kind == Pointer && type.pointee` before dereferencing; otherwise `offset_known = false` and the shape rules produce the diagnostic. | `field_addr_bad_operand`, `ptr_offset_bad_operand` (throw `SSA stack.addr malformed`, no crash); mutations removing either guard SEGV |
| M8-R18-3 stack `nullopt` extent silently accepted | Known Stack/Global origins now require a concrete extent (`SSA element address extent is not statically bounded`); the earlier `if (extent)` optional guard is gone. Unknown origins keep the caller-obligation early-out. | `stack_oob_offset2` (offset 8 of a 4-byte object); mutation removing the require reddens the suite |
| M8-R18-4 stack extent used the projection result as the object | Stack `Origin` records the `StackAddr` pointee layout (`object_size`/`object_known`); the extent is computed from that object minus the accumulated offset, with the projection element size as divisor. | `stack_field_claim1` (accept, field 1 of an 8-byte stack pair), `stack_field_claim2` (extent mismatch); mutation substituting the result pointee as object reddens the suite |
| M8-R18-5 missing fixtures for the fixed paths | Added all fixtures listed above plus `select_known_unknown_offset`. | suite green, 78 gate checks re-run, mutation list below |

Mutation evidence (all red, rc != 0): offset-ambiguity branch disabled, `offset_known` merge disabled, field/pointer-offset deref guards removed (SEGV), concrete-extent require removed, stack object replaced by result pointee.

Extent model unchanged otherwise: dynamic `slice.from.array`/`string.literal` extents stay trusted-lowering obligations (`reports/m8/OWNER_DECISION_EXTENTS.md`, `BLOCKER_DESIGN.md` §8).

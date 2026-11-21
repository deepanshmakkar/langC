I'll start by reading the design blocker document and the prior reviews.MILESTONE: M8 (design, round 10)
VERDICT: PASS
CRITICAL: 0  MAJOR: 0  MINOR: 0
FINDINGS: NONE (three non-blocking documentation notes at the end; neither blocks implementation)

**M8D-R9-1 — verified fixed**
- Arithmetic: `{u64,u64,u64}` → fields at 0/8/16; `field.addr(P,2)` = trace (P, known, 16) → [16,24) with count 8. `ptr.offset.unsafe(field.addr(P,0),2)` = 0 + 2*8 = 16 (03:131 element count) → [16,24). Same symbolic root, both known → §3 intersect → §6 reject. Byte scaling gives src [2,10), disjoint from [16,24) → wrongly accepted, so the test flips. Counterpart positive [0,8) vs [16,24) is accepted and flips the other way under byte scaling — both directions discriminate.
- Pass 1 accepts the operands: `Memcpy`/`Memmove` require 3 operands, dst/src `Pointer` with non-null pointee of kind ≠ `FatRef`, operand 2 `Usize` (src/ssa/typed.cpp:1407-1416); `FieldAddr` requires base `Pointer` + pointee `Aggregate`, `field_index < fields.size()`, `sameType(*inst.type->pointee, *field)` (:1354-1369); `PtrOffsetUnsafe` only requires `hasOneResult`, operand0 `Pointer`, operand1 integer, result `Pointer` (:1386-1391). New §1.5 u64==u64 passes.
- The rejection is the §6 diagnostic: the reinterpret-alias scan applies only to `AggregateCopy`/`Move` (:1479-1491), so no other pass-2 rule can fire first.

**M8D-R9-2 — verified fixed**
- reports/m8/BLOCKER_DESIGN.md:73 pins empty struct `{size 0, align 1, no fields}`; §2 size = alignUp(0,1) = 0, no division. Pass 1 `AggregateMake` needs `fields.size() == operands.size()-1` → 1 operand on `*Empty` is valid; §4 drops the size-0 range. §7:428-429 pins `layout(Empty)={0,1}` and the `aggregate.make` on `*Empty` regression.

**No regression** (spot-checked against §4-§8 and the prior review texts)
- M8D-12 (§3:118 wild root, §1.3 is_enum reject, §7:378-380, §8 limit); N-1 (§6 memmove overlap per 03:65, dynamic memcpy rejected before kill, §7:420-422); N-2 (non-enum field.addr base, copy/move keys on both operands, §7:393-394); N-3 (unconditional scan, §5.4:290-292, §7:423-424); N-4 (§7:363,366-369,422-423).
- F1 (§4:175, §6:328-333 ordering, §7:414-416); F2 (size-0 dropped §4:183, count-0 memcpy accepted §6:342, zero-size aggregate.copy rejected, §8(c)); F3 (03:65/112/131/62 anchors resolve correctly); F4 (§8 b/c); F5 (§1.2/§1.6/§8:450-454 + probe invariants in TRACEABILITY.md:24-33, both stack and global); F6 (§5.4:265-267).
- R5-1 (§4:183-185, §7:399-401,414-416); R5-2 (§8(a) mixed roots + count-0); R5-3/R53-2 (§1.5:45-49, §7:397-398); R5-4 (sticky known=false); R5-5 (§5.2:240 cites 5.4); R52-1; R53-1 (§1.5:48-49, §7:411-412); N4B-1 (index exception + §7:366-369); N4B-2 (scan-set definition + §7:382-385); R8-1 (§2:70, §7:426-428).

**Neutrality**: no source/sema/MIR/spec edit; `fromSsa` emits scalar types only (src/ssa/typed.cpp:2378, `scalarFromSema`), so new requires cannot break the driver; the negative catalogue ends in `assert(threw)` (tests/unit/ssa_ir_test.cpp:590) and the suite's positive aggregate test uses only non-enum `FieldAddr` + `Load`/`Store` (:184-206), so nothing flips.

**Non-blocking notes (recommend folding into the M8 commit)**
1. reports/m8/BLOCKER_DESIGN.md:73 cites `01:455`; the empty-struct sentence is 01:456 (455 is `unit` 0/1 + `never`). Correction: cite 01:456. Acceptance: the anchor resolves to the quoted rule. Inherited from the round-9 review's own anchor.
2. reports/m8/BLOCKER_DESIGN.md:75-78: `maxAlign(non-unit payloads)` is over an empty set for a unit-only enum. §2:78 pins the result (4/4) and 03:116 gives unit payloads no address, but pin `maxAlign = 1` (or `payloadOffset = 4`) to remove the div0 hazard. Acceptance: §7:363 unit-only enum layout is {4,4}, no div0.
3. §4's table gives `memcpy/memmove` only the written range; the source read range (`provenance(src)`, count) that §6 compares is only implied. One-line table addition; inferable from 03:65/134.

EVIDENCE: reports/m8/BLOCKER_DESIGN.md:60-82,242-298,312-349,351-429,430-455; reports/m8/TRACEABILITY.md:24-33; include/langc/ssa/typed_ir.h; src/ssa/typed.cpp:1354-1369,1386-1391,1407-1416,1479-1491,2378; tests/unit/ssa_ir_test.cpp:184-206,477-595; spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:62,65,106,110,112,116,120,128,131,134,207,211,214,215,236; spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:448-461; SCOPE.md:511-524.

Skipped: no build/probe run (src/ssa/provenance.cpp does not exist yet; the plan is design-only) — verdict is on implementability, not on executed evidence. Risk: the three notes stay open until the implementer applies them.
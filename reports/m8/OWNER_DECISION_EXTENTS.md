# Owner decision: hybrid extent/provenance model (M8)

Recorded 2026-11-21. Chosen option 3 of `reports/m8/OWNER_BLOCKER_ROUND_7.md`; does not waive any
M8 acceptance criterion.

1. Extents are enforced for compiler-owned stack objects, fixed aggregates, immutable globals and
   string literals through object-size metadata (`StackAddr` allocation type layout,
   `Function::globals` sizes).
2. Dynamic slice/string references are inseparable pointer-length pairs with a shared provenance
   identity: `FatCarrier{data,length}` and the carrier id, enforced by `slice.element.addr` and
   `element.addr` on carrier origins.
3. Dynamic allocation extents belong to their originating allocation operation; typed IR carries
   no runtime allocation registry.
4. `element.addr` bounds proofs must name the same carrier, equal the carrier/object length,
   come from the dominating success edge, and use the exact index operand; origins propagate
   through projections, `select` and phis, and disagreeing origins are rejected.
5. Dynamic extent validity is a lowering/caller obligation. Unknown or foreign provenance
   (parameters, `ptr.reinterpret.unsafe`) is never promoted to a verified extent; it is
   accepted unchecked and documented as such.

Invariants: a verified extent is only derived from a carrier pair or a known object size; the
proof length is a constant equal to the extent in elements; ambiguous origins never verify.

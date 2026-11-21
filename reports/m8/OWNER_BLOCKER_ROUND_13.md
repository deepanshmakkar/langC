# M8 OWNER_BLOCKER — remaining model decisions

Independent review round 13 still returns NEEDS_CHANGES (1 critical, 4 major, 2 minor). Two remaining classes need owner-level model decisions not fixed by spec 03:

1. **Pointer provenance / aggregate alias and Copy semantics (M2/M3).** The spec requires fresh non-overlapping destinations, Copy-only aggregate sources and move invalidation, but does not define pointer provenance/offset canonicalization, whether `ptr.qualify`/zero-offset/field/element addresses alias, or how a fat-reference field makes an aggregate non-Copy. A verifier cannot soundly accept/reject these without an owner-selected provenance model.
2. **CFG-aware debug/def renaming (M1).** Owner approved in-place renaming, but the model has no debug-reference edge metadata or definition-reaches-use representation for debug operands; implementing it requires either a new debug SSA value model or an owner decision to drop debug operands from renaming.

Also open ordinary defects: enum proof same-block/duplicate-edge bypass (C1), valid fatref loop load false rejection (m1), same-variant enum overwrite false rejection (m2), and missing positive gate fixtures (M4).

No M8 commit; prior accepted commits preserved. Final tree is not re-gated/re-reviewed after this report.

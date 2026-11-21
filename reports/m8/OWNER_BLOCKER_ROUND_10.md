# M8 OWNER_BLOCKER — normative IR design decisions

M8 remains NEEDS_CHANGES after round 10. Two remaining requirements need owner decisions, not ordinary implementation fixes:

1. **Enum-variant proof representation (R8-02).** Spec 03 requires `enum.payload` to be guarded by a dominating matching-variant proof, but the normative IR does not define an enum-proof kind, how `enum.make`/`enum.tag` create it, or whether `enum.payload` returns a pointer or a value. Round 9/10 added `BoundsProof.enum_variant/variant` plus a dominating `enum.make` scan, but this is an invented IR contract; valid source-form fixtures cannot be judged without an owner decision.
2. **SSA renaming/definition contract (R8-06).** `Variable` only carries block ids; `renameValues` has no normative signature or definition-value contract, and spec 03 §10 requires dom-tree renaming/edge-specific phis. Owner must authorize either (a) extending the typed model with explicit definition/edge metadata and an in-place renaming API, or (b) accepting an analysis-only `renameValues` and narrowing the M8 gate.

Also open but ordinary: R8-01 raw-store alias invalidation, R8-03 aggregate copy/move ownership/overlap, R8-08 test coverage, R8-09 docs.

No M8 commit; previous accepted commits preserved. Full gate passed on the staged tree before these last edits; final tree is not re-gated/reviewed.

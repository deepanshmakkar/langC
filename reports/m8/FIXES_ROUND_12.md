# M8 fixes — review round 12

- R8-02a: proof guard must be `BoolEq`/`Icmp Eq`; comparison result is the guard; comparison block condition drives the proof success block (`true_block == proof.block`).
- R8-02b: a later dominating `enum.make` with a different variant invalidates the proof.
- R8-02c: proofs used by both enum payload and element address are rejected; element address requires a non-enum bounds proof.
- R8-03: aggregate copy/move reject identical source/destination.
- R8-06: renaming rewrites uses per definition inside definition blocks (use-before-def keeps the phi/entry value) and no longer rewrites phi inputs to the phi. Edge-specific incoming values are constructed by `constructSsa`.
- R8-07: FatRef return with a value rejected; unit-return fatref test updated.

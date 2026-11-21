# M8 fixes — review round 13

- R8-02: enum proof guard is now a direct SSA comparison value, not a conflation with guard.valid_value. Requires equality compare (`BoolEq` or `Icmp Eq`), compare block == proof success block, condition == guard, true edge into payload, matching tag/variant constant and dominating matching `enum.make`.
- Later dominating `enum.make` with another variant invalidates the proof; proofs reused by element addresses reject.
- R8-03: identical aggregate copy/move operands reject; full offset alias analysis remains conservative/absent.
- R8-06: no-phi sequential definitions rewrite later same-block uses and terminator to the latest definition; phi graph rewrites terminator to latest in-block definition. Diamond/loop phi incoming values remain constructed at placement.
- R8-07: FatRef value return rejected; FatRef hidden-sret accepted.

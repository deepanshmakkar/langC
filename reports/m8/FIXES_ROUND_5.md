# M8 fixes — review round 5

- R5-01: `destroyPhi` cycle handling now spills the destination being overwritten, rewrites readers, then emits that copy; 3/4-cycles terminate. Added symbolic 3-cycle unit test.
- R5-02: descriptor state now flows across blocks by intersection of predecessor outputs; same-block store/load and predecessor store→successor load are accepted, sibling-path load rejected without a global flag. Slot bytes/alignment and memcpy live-descriptor rejection remain partial.
- R5-03: constant/boolean/comparison result types now checked against `inst.type`; null instruction types rejected.
- R5-04: constant `MIN/-1` division/remainder now select the `DivisionOverflow` trap kind; dynamic operands still use `DivisionByZero` for zero and overflow (residual).
- R5-05: trap kind must equal guard kind; unsigned overflow traps are rejected.
- R5-07: unreachable uses require a same-component successor path from definition to use; disconnected components are rejected.
- R5-08/R5-09: shape and test coverage remain partial; `FieldAddr`/fatref/slice checks and dedicated noreturn/descriptor/result-type tests still need work.
- R5-10: `REVIEW_ROUND_3.md` saved; ledger M7 status corrected.

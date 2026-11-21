# M8 fixes — review round 6

- R6-01: every constant and boolean/comparison/pointer/char result is now checked against `inst.type`.
- R6-02: signed division guards accept `DivisionByZero` or `DivisionOverflow`; constant `MIN/-1` source division/remainder selects `DivisionOverflow`. Dynamic operands remain `DivisionByZero`; backend still relies on the checked opcode trap, not CPU divide exception.
- R6-03: descriptor initialization is keyed by the exact descriptor-slot pointer value, flows by predecessor intersection; cross-slot, sibling-path and wrong-slot loads reject. Slot layout/alignment and live-descriptor memcpy prohibition remain partial.
- R6-04: noreturn direct/indirect terminators resolve signatures, require `Never` result and exact argument count/types.
- R6-05: `FieldAddr` requires aggregate pointee and in-range exact field type; `EnumPayload` proof and extract/enum completeness remain partial.
- R6-06: unreachable uses require a same-component successor path; disconnected components reject.
- R6-08: ledger M7 set PASS and M8 in progress; report claims narrowed.
- R6-09/R6-10/R6-11: construction/renaming completeness, unreachable guarded-use coverage, and 4-cycle copy count remain documented gaps.
- R6-07: regression tests still incomplete for descriptor, noreturn, result type and enum proof.

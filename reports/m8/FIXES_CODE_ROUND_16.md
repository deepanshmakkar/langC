# M8 extent model, round 16 (owner option 3)

Implements `reports/m8/OWNER_DECISION_EXTENTS.md`; see `reports/m8/BLOCKER_DESIGN.md` §8.

## Changes
- `include/langc/ssa/typed_ir.h`: `GlobalSymbol{id,size}` and `Function::globals`.
- `src/ssa/typed.cpp`:
  - Pointer origins are a fixpoint over `{carrier, stack, global}` and reject conflicting
    sources (`"SSA element address origin is ambiguous"`); `stack.addr` uses its allocation's
    pointee layout, `global.addr` its symbol id.
  - `element.addr`: carrier origins must match the proof carrier and carrier length; stack and
    declared global origins require a constant proof length equal to the object extent in
    elements (`"SSA element address extent length mismatch"`); undeclared globals are rejected
    (`"SSA element address global symbol out of range"`); unknown/foreign origins stay unchecked
    caller obligations and are never marked verified.
- Fixtures: `stack_extent_positive`, `stack_extent_oversized`, `global_extent_positive`,
  `global_extent_unknown_symbol`, plus the existing carrier/origin matrix.
- Mutations: disabling the length check, the stack origin branch or the global origin branch
  each turns the suite red (rc 134).

## Evidence
- 78 PASS / 0 FAIL; 9 configurations 19/19 (`reports/m8/checks.tsv`, `test_counts.tsv`).

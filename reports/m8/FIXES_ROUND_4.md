# M8 fixes — review round 4

- R4-01: guard split remapping no longer redirects branch targets; only phi predecessor edges point at the guard-success block. Non-entry source division/remainder verifies.
- R4-02: `constructSsa` records each placement's own phi index; multiple variables at one join no longer share the last phi.
- R4-04: source add/sub/mul/unary negation now project to checked opcodes with guard/trap blocks; constant chains are folded. Division/remainder still use a single `DivisionByZero` guard kind for both zero and signed overflow; the checked opcode carries the trap.
- R4-05: `destroyPhi` chooses copies whose destinations are not needed by another pending copy, fixing 3+-cycles.
- R4-06: instruction `type` must exist; integer/boolean constant result types must match `inst.type`.
- R4-07: unreachable dominance now requires a successor path from definition block to use block.
- R4-08: `DivisionOverflow` guards are only accepted for signed division/remainder producers.
- Remaining documented gaps: fat descriptor slot state is block-local (no cross-block dataflow/slot bytes), `FieldAddr`/fatref/slice shape checks partial, noreturn callee lookup not implemented, `renameValues` remains metadata, tests do not cover every new negative.

# M8 — typed-SSA boundary traceability

Owner amendment: `SCOPE.md` §12, 2026-11-18; `PROJECT_LEDGER.md` M8 Owner Decision.

## Delivered within the approved boundary

| Requirement | Implementation | Evidence |
|---|---|---|
| Implemented typed value/opcode model (deferred families listed below) | `include/langc/ssa/typed_ir.h` | `tests/unit/ssa_ir_test.cpp` families |
| CFG, reachability, dominators, dominance frontier | `src/ssa/typed.cpp` `analyzeCfg` | loop, irreducible, dominance tests |
| Liveness and phi placement | `placePhis`, liveness vectors | liveness/phi tests |
| Phi destruction / parallel copies | `destroyPhi` | cycle/copy tests |
| Critical-edge splitting with phi repair | `splitCriticalEdges` | critical-edge tests |
| Fat-reference pairing and guards | carriers, `FatrefMake/Load/Store/Data/Length` | fat-reference/merge tests |
| Bounds-proof binding and dominance | `BoundsCheck`, `BoundsProof` verification | bounds tests |
| Implemented verifier contracts for the covered catalogue (deferred families below) | `verify(Function/Program)` | injected-invalid tests |
| Source pipeline wiring | `src/driver/main.cpp` adapts accepted SSA via `typed_ssa::fromSsa` and calls `typed_ssa::verify` | ctest source/regression suites |

## M8 design acceptance notes (review findings M8D-14, M8D-6, F5)

- `enum.payload` proof: the tag-equality on the successful edge is the
  `03_IR_AND_OPTIMIZATION_SPEC.md:62` "verifier-checked proof token" branch. The
  externally initialized enum case (a parameter or aggregate field with no dominating
  `enum.make`) relies on that branch; `SCOPE.md:524`'s matching-`enum.make` wording is
  read through the normative 03:62 alternative. No `SCOPE.md` or spec edit.
- `stack.addr` allocation identity: equal `Instruction::allocation` id iff one frame
  object; different ids denote distinct, non-overlapping frame objects; subobjects use
  `field.addr`/`element.addr`/`ptr.offset`, never a second `stack.addr`. The verifier
  has no frame-object table and cannot check this; it is a producer invariant. A
  same-object/two-id producer is a producer bug, not an accepted input.
- `global.addr` symbol identity: equal operand token iff one global symbol; distinct
  tokens denote distinct symbols, so distinct tokens are disjoint roots. The verifier
  cannot check tokens; same class of unverifiable producer invariant as `stack.addr`.
  A one-symbol/two-token producer is a producer bug, not an accepted input (F5).

## Deferred and traceable

- Source-frontend parsing/typechecking for the complete M8 opcode catalogue (aggregates,
  enums, references, fat values, bounds guards) is not part of M8 under the owner
  amendment. Existing accepted scalar constructs are adapted and verified; families not
  expressible in source are synthetic typed-IR fixtures.
- Physical 16-byte fat-reference layout and byte-copy restrictions are deferred to the
  ABI/runtime and later backend milestones.
- `constructSsa` performs phi insertion and use rewriting for the current block-definition
  model; a full source-variable/versioning API remains deferred. `placePhis` and
  `destroyPhi` implement placement and parallel-copy destruction.
- No M9 work is authorized by this amendment.

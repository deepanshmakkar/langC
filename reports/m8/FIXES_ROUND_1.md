# M8 review round 1 — fixes under owner-approved boundary

Owner amendment: complete typed-SSA engine/verifier at the IR/model boundary; source
frontend unchanged; existing source-to-SSA path wired to the project-owned typed verifier;
synthetic fixtures for unexpressible families (`SCOPE.md` §12, `PROJECT_LEDGER.md`).

## Boundary / wiring

- `src/driver/main.cpp` adapts every accepted source `ssa::SsaProgram` through
  `typed_ssa::fromSsa` and runs `typed_ssa::verify`; no accepted source program reaches
  the typed verifier through a disconnected path. The scalar lowering remains the input
  consumed by the LLVM backend.
- `tests/unit/ssa_ir_test.cpp::testSourcePipelineAdapter` verifies a source-shaped
  function and a division projection through the adapter.

## Verifier fixes

- Parameter `source_index` range and address operand counts/types validated; field,
  element and pointer-offset shapes checked.
- Aggregate/unit returns and checked negation result shapes corrected; indirect calls use
  a function-pointer callee and validate its signature; direct/indirect calls separated.
- Bounds proofs now bind to exactly one `BoundsCheck` guard, its base token, index,
  length and validity result; proof dominance retained.
- Fat descriptor initialization required for `FatrefLoad`; paired phi components must be
  the carrier data/length destinations with matching component types.
- Pointer/integer conversions and integer extension/truncation widths validated; load/store
  reject aggregate, fat-reference and unit pointees; memory operations require counts.
- CFG duplicate edges canonicalized; standard immediate-dominator dominance frontier;
  phi operands included in liveness; terminator uses filtered by block definitions;
  critical-edge splitting repairs target phi predecessors.
- Unreachable definitions no longer fail reachable dominance queries; guarded values
  cannot be returned or used as another condition; every guard requires a producer;
  signed division/remainder may trap with `DivisionOverflow` as well as
  `DivisionByZero`.
- Calls may declare summaries without the fixed non-call effect equality; call effect bits
  are range-checked and `may_trap` remains consistent.

## Evidence / docs

- `reports/m8/M8_IMPLEMENTATION.md` corrected spec path and scope/limitations.
- `reports/m8/TRACEABILITY.md` records delivered requirements and deferred source
  integration.
- Gate regenerated on the frozen staged tree; exact diff/hash regenerated and re-reviewed.

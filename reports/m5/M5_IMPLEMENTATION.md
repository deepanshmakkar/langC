# M5 — MIR and ownership baseline evidence

Base: `3d460a165824` (post-bridge docs commit).
Scope authority: `SCOPE.md` §9.2, `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md` M5,
`02_OWNERSHIP_AND_BORROW_CHECKER.md` §3–§4 and §9–§10.

## Implemented

- `MirPlace` / `MirProjection` roots (local/global/static) and projections (field, constant/dynamic index, shared/mutable/raw deref) in `include/langc/mir/mir.h`; M5 checks whole-local places and diagnoses projections.
- M5 MIR operations: whole-local `Move`, `StorageLive`, `StorageDead`, `Drop`,
  `DropIfInitialized`; per-local `needs_drop` and `mutable_binding`.
- `analyzeInitialization` in `src/analysis/ownership.cpp`:
  - non-empty `{U,I,M}` powerset state per local; union at CFG joins;
  - deterministic worklist to a least fixed point, including loop backedges;
  - parameters start `{I}`, other locals start `{U}`, `StorageLive` resets to `{U}`;
  - reads/copies/drops require `{I}`; whole move requires `{I}` and sets `{M}`;
  - `E0401` uninitialized/maybe-initialized (with incoming-predecessor notes), `E0402`
    use-after-move (with move-origin span), `E0403` partial move/projection, `E0409`
    assignment to an immutable binding;
  - returned needs-drop values are moved into the return slot, not dropped;
  - overwrites evaluate the RHS into a temporary, drop the old destination, then move
    the temporary in, so a read of the destination sees the old value;
  - idempotent normal-path drop insertion: `Drop` for definitely initialized locals,
    `DropIfInitialized` for path-dependent state, reverse declaration/parameter order,
    before `StorageDead`, and before overwritten destinations;
  - a post-elaboration verifier checks reachable exits for missing/extra drops,
    overwrite/StorageDead coverage, conditional-drop legality and canonical operands;
  - `DropFlag{local, parameter_initialized}` descriptors are reported alongside
    `drop_flags`; `DropIfInitialized` is the predicate over that logical flag;
  - unreachable blocks are excluded from diagnostics and drop insertion.
- Driver runs the analysis after MIR verification; MIR diagnostics flow through the
  normal diagnostic formatter. M5-only operations are explicitly rejected by SSA
  lowering until the M8 typed-SSA expansion.
- Lowered source locals and parameters are immutable (`mutable_binding=false`), and
  parameter metadata is validated in both directions; source mutability syntax is
  outside the accepted subset. Compiler temporaries keep their own mutability and
  drop state.
- Storage/drop operations accept only whole local places in M5; non-local roots and
  projections are rejected (E0403) and deferred to M6.
- Unit evidence in `tests/unit/ownership_test.cpp`: straight-line move, use-after-move
  with origin span, maybe-initialized read with predecessor notes, reinitialization,
  branch/return operand reads, return-value move, overwrite-after-read, conditional
  initialization/drop, loop backedge, exact drop counts/order (including two loop
  iterations), parameter reverse-order drops, immutable writes of every kind, partial
  move, StorageDead drop-first, drop flags, idempotence, missing-drop verification and
  unreachable-block handling, E0409 for every write kind, lowering-level mutability,
  destroyed-origin labels, move+drop join origins, projected-drop rejection, verifier
  negative branches and metadata/range rejection.

## Gate evidence

- `reports/m5/checks.tsv`: 61 checks PASS, 0 failures.
- `reports/m5/test_counts.tsv`: 9 configurations × 15/15 tests.
- `reports/m5/run_checks.out`: gate exit 0.
- `reports/m5/logs/ctest-*.log`: ownership test included in CTest.
- Full gate covers build, unit/positive/negative/regression, bridge contract 105,
  M2/M3/M4 suites, ASan/UBSan, formatting, clang-tidy, version and diff checks.

## Limitations / next boundary

The accepted source subset still has no mutable locals, aggregates, references or
Drop-bearing source types, so move/drop behavior is exercised through synthetic MIR
unit CFGs rather than source programs. The M5 place model is present, but non-local
roots and projections are rejected at the move boundary until M6 loan/place lowering;
M7 adds Drop types and closures, and M8 lowers explicit drops into typed SSA.

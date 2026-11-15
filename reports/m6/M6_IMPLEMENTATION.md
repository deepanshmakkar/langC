# M6 implementation — borrow checker and NLL

Base commit: `e7b860d776a4` (M5 accepted `5b51fd72436e`).

## Delivered

- Typed MIR loan model: shared/mutable loans with stable IDs, parent links, origin span and
  block/instruction, parameter/static provenance, and reborrow child loans.
- Forward may-loan fixed point over the CFG, including loop backedges and branch joins.
- Backward reference-carrier liveness (NLL): loans end at the last use of the carrier; terminator
  conditions/returns are uses; storage/drop instructions are not uses.
- Place overlap: same root by projections; distinct roots overlap only through deref projections;
  distinct struct fields and constant array indices are disjoint; dynamic indices and derefs are
  conservative.
- Conflicts: shared/shared borrows coexist; mutable borrow, write, move, drop and shared borrow
  against a mutable loan conflict. Mutable-reference `Copy` is rejected in favour of move/reborrow.
- Reborrowing: child loans suspend the parent; a second live child of the same parent is rejected;
  shared parents cannot be reborrowed mutably; nested children resume when dead.
- Return/outlives: local-only referents cannot escape; `'static` and a declared parameter lifetime
  are honoured, including reborrows of that parameter. A function result may also declare a
  parameter-return contract.
- Fat references are one logical carrier with `fat_reference`; slice coercion checks a fixed array
  and the declared length.
- `BoundsCheck` MIR instruction carries base place, index, length and proof id; the ownership
  verifier validates operands and required proof; the borrow checker checks the reads. It is
  preserved for SSA but rejected there until M8 lowering.
- Driver integration runs definite initialization first, then borrow/NLL, then drop validation
  and SSA. Existing scalar programs are unaffected.
- Call results conservatively inherit the loan sets of reference arguments; a result with no
  reference argument gets a local call loan and cannot escape.
- Moving an exclusive reference, including passing it by value to a call, consumes the carrier;
  later use is E0402.

## Diagnostics

- `E0402` use or return of a moved reference carrier.
- `E0404` loan conflict, with loan-origin labels.
- `E0405` referent does not outlive the loan (storage dead / returned reference escapes).
- `E0406` invalid `Copy` of a mutable reference (move or reborrow instead).
- `E0407` invalid reborrow (non-reference, no live carrier, mutability, suspended parent,
  duplicate live child).

## Tests

`tests/unit/borrow_test.cpp` — 87 test definitions (86 dispatched plus one shared helper): aliasing matrix, NLL last-use,
disjoint fields/indices, dynamic overlap, reborrow suspension/resume/duplicate/mutability,
shared-child parent reads, escape and storage-dead, return lifetime/kind contracts, slice
coercion/fat carrier across branches/copy/return/StorageDead, drop/move conflicts, calls
(including mutable call-result aliasing and consumed arguments), branch/loop joins, bounds
initialization/verifier/reference-index rejection, mutable-carrier copy, shared reborrow
siblings, deref writes, parameter forward/move, region outlives metadata, carrier counts.

`tests/unit/ownership_test.cpp` updated for the M6 boundary: borrow analysis no longer rejects
non-Copy locals (arrays/references); drop analysis remains Copy-only in this subset.

## Limitations (documented, not waived)

- The source frontend still has only `i32`/`bool`/`unit`; references, arrays and structs are not
  accepted by the parser/type checker. M6 is therefore exercised through typed synthetic MIR;
  `tests/unit/borrow_test.cpp` is an explicitly tagged borrow-only harness (not every fixture is
  initialization-clean), with a driver-pipeline fixture proving verifier→init→borrow integration
  and existing scalar programs unchanged.
- Call signatures do not yet carry general lifetime parameters; call results are conservatively
  tied to all reference arguments rather than to a precise signature lifetime. Region points are
  computed from live carriers (including copied carriers), call constraints are added to an
  outlives relation closed to a fixed point, and the solved relation is what E0405 checks.
- `BoundsCheck.bounds_proof` is a verifier token, not a local; it is required to be present but is
  not part of the ordinary initialization/range domain.
- Call results retain all inherited argument loans for aliasing/conflict checks and a distinct
  call loan for region constraints; parameter/static provenance is inherited.
- Borrowing a reference-valued local carries the stored reference's loans; deref loads propagate
  the stored loan set and count the stored local as a use; projected Copy/Move stores update the
  stored reference. Branch-condition reads are conflict-checked only for live carriers. Writes to
  whole reference carriers are rejected while a live loan covers that carrier.
- Conservative limitation: a deref use keeps the pointee local live even if the carrier was
  retargeted earlier in the same block (dead-carrier over-approximation; no unsafe acceptance).
- Slice coercion requires a whole fixed-array local and records the loan over that array;
  source-level slices are not yet expressible, so verification is synthetic-MIR.
- Fat references follow the language spec's one logical carrier whose data pointer and length
  are inseparable; physical two-word layout is deferred to M8.
- `BoundsCheck` is represented and validated but not lowered to SSA until M8.

## Gate

`reports/m6/run_checks.sh` records 9 compiler/configuration combinations, ctest counts, format,
clang-tidy, contract suites, sanitizer instrumentation, version/help, ELF and diff checks under
`reports/m6/logs/` plus `checks.tsv`, `test_counts.tsv`, `run_checks.out`.

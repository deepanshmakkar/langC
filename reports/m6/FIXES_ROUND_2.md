# M6 review round 2 fixes

Review: `reports/m6/REVIEW_ROUND_1.md` plus the round-2 independent result (saved as
`reports/m6/REVIEW_ROUND_2.md`). Verdict NEEDS_CHANGES: 2 critical / 7 major / 7 minor.

- C1 mutable call result: reference-argument loans are snapshotted before exclusive arguments are
  consumed; the result inherits them and aliasing a still-live result is E0404.
- C2 reborrow of a moved carrier: diagnosed as E0402 before child-loan creation; `childLoan`
  bounds-guards the parent id.
- M1 parameter forwarding/move: parameter loans use a deref pointee place and record their carrier;
  bare carriers no longer overlap their own pointee. Forwarding/moving `&mut` parameters is valid.
- M2 disjoint child reborrows: child places compose the parent place with post-deref projections;
  child conflict checks are place-overlap aware.
- M3 regions/outlives: `Loan.region` plus `BorrowReport.outlives` records call-result/argument
  relations; the direct loan-set carrier remains the enforcement mechanism. This is deliberately
  conservative and documented, not a separate region-variable fixed point.
- M4 bounds checks: MIR verifier rejects reference index/length and non-array/fat bases; the
  initialization pass treats base/index/length as reads; proof is a verifier token, not a local.
- M5 static borrow roots are accepted by the borrow MIR verifier; local range applies only to
  `Local` roots.
- M6 fat carriers: branch, copy, return, and StorageDead tests; return kind/mutability/fatness and
  slice coercion are validated. Projection array-to-slice remains out of the source subset.
- M7 pass order: `analyzeInitialization(false)` → `analyzeBorrowing` → `analyzeInitialization(true)`
  (drop elaboration/coverage) → `checkDrops` → SSA.
- m1 access-aware child conflicts allow reading through a shared parent while a shared child lives;
  writes/moves/mutable borrows remain E0407/E0404.
- m2 diagnostic deduplication uses code+span+file, so distinct codes at one span survive.
- m3 the old borrow.h `checkBorrowing` declaration is removed; the M4-compatible boundary lives in
  ownership and delegates to `analyzeBorrowing`.
- m4 tests now have non-vacuous call-result/consumption, forward/move, disjoint-child, static,
  bounds-initialization and return-kind cases.
- m5 proof tokens are no longer range-checked as locals.
- m6 MIR verifies borrow flags/slice/reborrow and return reference consistency.
- m7 evidence regenerated on the frozen staged tree after all code changes.

Borrow corpus: 50 tests. Full gate evidence is regenerated after staging.

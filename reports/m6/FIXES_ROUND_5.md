# M6 fixes — independent review round 5

Reviewed hash: `c73a5eb6a5696eb6d6443d7cdf270f55d8cf7279e7a57a474b76074a9beaa7b6`.
Verdict: NEEDS_CHANGES (1 critical / 5 major / 4 minor).

- R1 fixed: slice coercion is accepted only for a whole fixed-array local; the loan is recorded
  over that array, and `verifyInitialization` rejects projected array sources. A mutable borrow
  or write to any element conflicts while the slice is live; tests cover whole-array recording,
  element conflict, and verifier rejection.
- R2 fixed: StorageDead no longer runs access/suspension checks or reports moved-carrier E0402;
  it only reports referent-storage E0405. Moved-reference and suspended-parent StorageDead are
  accepted.
- R3 fixed: a reference returned after its carrier's storage ended reports E0405 instead of
  silently returning.
- R4 fixed: regions are solved per function over that function's loans and constraints; two
  functions no longer share block-indexed regions or emit spurious E0405.
- R5 fixed: call results receive distinct call loans tied to argument loan regions; the outlives
  relation is composed to a fixed point and checked after composition. Disabling composition
  fails `testRegionOutlivesClosure`.
- R6 fixed: `reports/m6/REVIEW_ROUND_4.md` saved; request points to round-5 evidence.
- R7 fixed: moved-carrier E0402 diagnostics carry a move-origin label.
- R8 fixed: disjoint parent-field tests keep the child reborrow live by moving it out after the
  access.
- R9 fixed: projected Move marks its source moved; use-after-move reports E0402 in the borrow
  report.
- R10 fixed: duplicate slice guard removed (verifier owns shape); the compatibility shim includes
  code, file, offset and message.

Evidence: 70 borrow tests, 16/16 ctest, gate rerun pending on the new tree.

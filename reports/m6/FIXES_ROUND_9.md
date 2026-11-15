# M6 fixes — independent review round 9

Reviewed hash: `0277dd973a92ce35364b571b03f42e58a270db370d5cdfb9f2b78e588ec2b19f`.
Verdict: NEEDS_CHANGES (1 critical / 0 major / 2 minor).

- M6-R9-1 fixed: Copy, Move, Borrow and Call destinations that are whole reference
  carriers now check for a live loan over the carrier. A dedicated `checkReferenceWrite`
  catches `y = r`, `y = move r`, `y = &w` and `y = call()` while `q = &mut y` is live,
  without treating an unrelated parameter's deref as aliasing the fresh local.
  Regressions: `testCopyIntoBorrowedCarrierConflicts`,
  `testMoveIntoBorrowedCarrierConflicts`, `testBorrowIntoBorrowedCarrierConflicts`,
  `testCallIntoBorrowedCarrierConflicts` (one E0404 each).
- M6-R9-2 documented as a conservative over-approximation: a deref through a reference
  local counts its stored referent local as a use even when the carrier was retargeted
  earlier in the block; it can reject a dead-carrier case but does not accept an unsafe one.
- M6-R9-3 fixed: implementation report now states the reference-carrier write checks and
  the R9-2 limitation; old overstatement removed.

Evidence: 85 borrow tests; 16/16 ctest; full gate rerun on the frozen staged tree.

## Round-10 follow-up

- Dispatched all six follow-up tests from `main` (four carrier-write wrappers plus
  `testSharedLoanCarrierWriteConflict` and `testCarrierWriteAfterLastUseAllowed`); the
  mutable carrier fixtures now use a mutable deref and distinct spans. 87 test definitions,
  86 dispatched tests plus one shared parameterized helper.
- Removed dead `argument_loans` state from Call transfer.
- Final evaluated tree digest: `reports/m6/diff.sha256`, generated from
  `git diff --cached -- . ':(exclude)reports/m6/M6.diff' ':(exclude)reports/m6/diff.sha256'`
  after all edits. Gate completed: 2026-11-15 10:48:57.

## Round-12 follow-up

- Shared carrier fixture load now uses span 40..41, distinct from the write span, so a second
  E0404 cannot be hidden by diagnostic dedup.
- REVIEW_REQUEST test count corrected to 87 definitions / 86 dispatched.
- Gate completed: 2026-11-15 11:17:49.

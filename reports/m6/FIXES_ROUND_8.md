# M6 fixes — independent review round 8

Reviewed hash: `2f79e594c2c906a43b9c8e9f2dc9f9f1b6e018f074f961ccafffa22278d6e2fd`.
Verdict: NEEDS_CHANGES (2 critical / 2 major / 1 minor).

- M6-R8-1 fixed: liveness now treats a deref through a reference-to-reference as a use of the
  stored reference local, so the stored loan is active at `StorageDead` of its referent.
- M6-R8-2 fixed: a Move whose destination is a projected deref performs the same strong update of
  reference-valued storage as Copy before marking the source moved. Move regression added.
- M6-R8-3 fixed: the projected-store tests reload through the stored reference (`c = *b`) rather
  than keeping the original carrier live, and include a Move variant. Disabling the Copy store
  update now fails the suite.
- M6-R8-4 fixed: branch-condition conflict checking filters carriers by block live-out, matching
  `activeLoans`; `testBranchConditionAfterLoanLastUse` proves no E0404 after the loan's last use.
- M6-R8-5 fixed: this report and `M6_IMPLEMENTATION.md` state the actual Copy/Move paths and
  mutation-checked tests.

Evidence: 80 borrow tests; 16/16 ctest; full gate rerun on the frozen staged tree.

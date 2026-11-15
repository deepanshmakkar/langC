# M6 fixes — independent review round 7

Reviewed hash: `75d66cc66445001071f54cdb125fc0d5ab900995ecbd276f24bf482e9a62570b`.
Verdict: NEEDS_CHANGES (1 critical / 1 major / 1 minor).

- M6-R7-1 fixed: borrowing a reference-valued local now carries the stored reference's loans,
  and a load through a dereference propagates the stored reference's loan set rather than the
  pointer local's loans. A projected store through a reference updates the stored reference
  state. Regressions cover reload after `StorageDead` and a projected store.
- M6-R7-2 fixed: branch-condition reads now run conflict checking against live mutable loans at
  the terminator; `testBranchConditionReadConflicts` covers it.
- M6-R7-3 fixed: `chain_loan` selection now handles the `kNoValue` initial value, so call
  constraints target the newest call loan. Composition-disabled build fails
  `testRegionOutlivesClosure`; normal suite passes.

Evidence: 79 borrow tests; 16/16 ctest; full gate rerun on the frozen staged tree.

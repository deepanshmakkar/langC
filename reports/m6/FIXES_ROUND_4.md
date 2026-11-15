# M6 fixes — independent review round 4

Reviewed hash: `d20f7a9f3b62967d620920dfa11e3a95fb62dcc23b67087157e6bfd8b8a1ae29`.
Verdict: NEEDS_CHANGES (1 critical / 4 major / 3 minor).

- F1 fixed conservatively: region points come from live carriers whose loan set contains the
  loan, including copied carriers; the relation is closed transitively, but genuine composition
  and per-function solving are completed in round 5. Cross-block call probe emits no E0405; a transitive call chain adds the
  derived outlives pair (`testCrossBlockCallRegion`, `testRegionOutlivesClosure`).
- F2 fixed: every leading-deref access resolves through all allowed loans (children preferred)
  and composes the post-deref projections. Base loans and parent-field accesses no longer
  conflict with unrelated or disjoint loans; sibling/whole-parent controls remain E0407
  (`testDisjointBaseReferenceAccess`, `testDisjointParentFieldAccess`,
  `testReadDisjointParentField`).
- F3 fixed: a projected Move through a reference marks the source moved after the read; later use
  is E0401 (`testProjectedMoveConsumesSource`).
- F4 fixed: slice projection coercion is accepted and tests assert the loan place/region; fat
  carrier region spans branch blocks; fat call-result region is non-empty.
- F5 fixed: `testPipelineBorrowConflict` runs verifier → init(false) → borrow and asserts E0404.
- F6 fixed: `testCopyWriteThroughMutableReferenceAccepted` asserts the accepted mutable case;
  shared rejection remains.
- F7 fixed: slice-coercion verifier guards source root/range before indexing;
  `testStaticSliceCoercionRejected` expects a verifier error.

Evidence: 63 borrow tests, 16/16 ctest, full 9-config gate 62 checks PASS.

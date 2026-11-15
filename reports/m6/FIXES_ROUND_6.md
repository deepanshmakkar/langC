# M6 fixes — independent review round 6

Reviewed hash: `bf1099498bfb3c85f516988530bc9b3e952e010f1bea34942a3fcd44698b567b`.
Verdict: NEEDS_CHANGES (1 critical / 3 major / 2 minor).

- F1 fixed: a call result now keeps every inherited argument loan in its carrier set, plus a
  distinct call loan. A joined result therefore conflicts with either possible referent and
  reports referent death for either. Tests cover a branch-joined result with a conflicting write
  and with `StorageDead`.
- F2 fixed: the call loan inherits parameter/static provenance (and referent place) from its
  input loan. Returning a call result tied to a parameter or `'static` no longer reports E0405;
  tests cover both.
- F3 fixed: `Copy` with a projected destination no longer clears the copied reference value's
  carrier; only whole-local destinations update carrier state. A projected copy leaves the source
  carrier live, so referent death is reported.
- F4 fixed: call constraints/outlives are deduplicated and the report is stable across repeated
  analysis; a three-call chain has unique direct and composed pairs, and repeated analysis reports
  identical counts.
- F5 fixed: outlives composition iterates over the growing relation, not only the original
  constraints. The three-hop closure is present; disabling composition fails
  `testRegionOutlivesClosure`.
- F6 fixed: a `Move` whose source has a dereference projection does not mark the reference carrier
  moved; moving a referent no longer poisons the carrier.

Evidence: 76 borrow tests, 16/16 ctest; full gate rerun on the frozen staged tree.

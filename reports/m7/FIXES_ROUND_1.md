# M7 round-1 fixes after owner scope approval

Owner approved option 1 (typed-model engine boundary) on 2026-11-15; recorded in
`SCOPE.md` §12 and the ledger. Source-frontend integration remains explicitly
deferred and traceable in `reports/m7/TRACEABILITY.md`.

- F1: resolved by owner amendment; scope/report wording now states the engine
  boundary and does not claim source syntax support.
- F2: `ClosureChecker::call` performs FnOnce residual drops itself in reverse
  capture order, once; later caller `dropEnvironment` is a no-op. Spans come from
  the call.
- F3: package-cumulative instance/code budgets, defaults 10,000 instances and
  depth 64; tests cover 40-deep success, 70-deep rejection, 300 cumulative
  instances, cumulative instance cap, and code-size cap.
- F4: valid local `Drop` impl (`fn drop(&mut self)`, local nominal, one method) is
  accepted; malformed/foreign/duplicate/missing-user_drop impls are E0304.
  `Copy` remains reserved.
- F5: `implementsTrait("Drop")` requires a validated Drop impl, not merely
  `needsDrop`.
- F6: `Vec`/`String` are modeled non-Copy and needing drop; tests assert both.
- F7: method resolution compares receiver kind, argument types and optional
  trait-in-scope list; mutable receiver requires a mutable binding; associated
  lookup compares arguments.
- F8: bounds are per type parameter for functions, traits, impls and methods;
  swapped bounds are rejected.
- F9: use after drop, and any use after FnOnce consumption, is E0402.
- F10: capture Copy/drop flags are derived from `GenericChecker` when supplied;
  closure `Type` implements Fn/FnMut/FnOnce bounds (Fn ⊂ FnMut ⊂ FnOnce).
- F11: orphan check strips reference wrappers to the outermost nominal, so
  `&Local` is local and `&Foreign` is rejected.
- F12: gate script renamed M7, release check requires an existing uninstrumented
  binary, unit binaries print their test counts, and reports are corrected.
- F13: duplicate capture names are E0408.

Tests: 16 generics + 21 closure; ctest 18. Full 9-configuration gate and exact
diff/hash are regenerated after these changes.

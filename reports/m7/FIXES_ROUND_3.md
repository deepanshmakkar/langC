# M7 round-3 fixes

Independent reviewer `del_mwi17w5e_1xqm` returned NEEDS_CHANGES on reviewed
staged hash `bb02351448e5a24863b3606a3cea77fdee503716352cca79730deb7f3e8f2e53`
(0 critical, 3 major, 5 minor). Full review: `REVIEW_ROUND_3.md`.

- M7R3-1: generic trait impl arguments are now substituted from the receiver
  binding before trait-parameter binding. `resolveMethod(S<i32>, "f", {i32})`
  finds the concrete parameter and `{bool}` does not; `implementsTrait` requires
  exact trait argument arity and concrete equality after substitution.
  Regression: `testGenericImplSubstitutionSelfAndTraitArguments`,
  `testLookupBoundsAndDropCoherence`.
- M7R3-2: impl and method bounds are evaluated during lookup
  (`boundsSatisfied`), including inherited method type parameters bound from
  actual arguments. `S<bool>` does not select a `T: Display` impl or method;
  `S<i32>` does. Regression: `testLookupBoundsAndDropCoherence`.
- M7R3-3: Drop impls now go through normal type/arity/orphan/bounds validation
  and structural overlap detection; the duplicate string set is no longer a
  bypass. Unknown `Foo<X>`, spurious `Drop<i32>` and generic/concrete overlap
  produce diagnostics, and `implementsTrait` returns false when more than one
  Drop impl matches. Valid generic local Drop remains accepted. Regression:
  `testLookupBoundsAndDropCoherence`, `testDropImplBoundAndVecCopies`.
- M7R3-4: orphan traversal guards empty reference arguments; malformed impl
  self types produce diagnostics without throwing. Regression:
  `testClosureInstanceKeysAndMalformedImpl`.
- M7R3-5: inherent lookup stores the substituted signature, so parameters and
  `Self` results are concrete. Regression:
  `testGenericImplSubstitutionSelfAndTraitArguments`.
- M7R3-6: `call()` after `dropEnvironment()` is E0402 and does not increment the
  call count or drop again; both Fn and FnOnce-shaped inputs covered.
  Regression: `testCallAfterDropRejected`.
- M7R3-7: tests and reports no longer claim the earlier incomplete fixes closed;
  the round-2 note points here, and the new tests cover the above.
- M7R3-8: monomorphization instance keys include closure capture/drop flags, so
  distinct closure types no longer collapse to one instance. Regression:
  `testClosureInstanceKeysAndMalformedImpl`.

Current boundary remains the owner-approved typed-model engine; source-level
generics, traits and closures are deferred in `TRACEABILITY.md` and not claimed
complete.

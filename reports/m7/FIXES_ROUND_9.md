# M7 round-9 fixes

Independent reviewer `del_mwjhxdet_i4c0` returned NEEDS_CHANGES on hash
`2470a4c19210b1243e58f2d1c84ff5805cacc075c2c5b5c9299d21a8fe5dbfa2`
(0 critical, 0 major, 2 minor). Full review: `REVIEW_ROUND_9.md`.

- M7R9-1: duplicate method-generic coverage was trait-declaration-only. Added
  an inherent `f<T,T>` fixture, a trait-impl `f<T,T>` fixture (trait declares
  `f<T>`), and a clean single-generic acceptance case. All duplicates E0202;
  the single case is E0202/E0304-free.
- M7R9-2: `sameSignature` compared bound lists order-sensitively. Bounds are
  now normalized per parameter index to sets before comparison, padding
  missing trailing entries as empty. Reversed bound order is clean; missing
  bound still E0304. Regression added.
- Removed the dead trait-parameter erase loop in expected-method comparison
  (`expected_original.type_parameters` now used) and updated review history.

The owner-approved typed-model boundary is unchanged; source-level
generics/traits/closures remain explicitly deferred and no completeness is
claimed.

# M7 round-7 fixes

Independent reviewer `del_mwjffg2y_uotm` returned NEEDS_CHANGES on hash
`442934da87e3c5208fc6cb0055f3727e3276deace3a2819c706877cc103a6f96`
(0 critical, 1 major, 1 minor). Full review: `REVIEW_ROUND_7.md`.

- M7R7-1: `implementsTrait` used one binding map for trait and impl parameters.
  It now matches trait arguments in a separate `trait_bindings` map, copies
  only impl-parameter bindings back into the impl map, evaluates impl bounds
  against the impl map, and evaluates trait-parameter bounds against the trait
  map. Regression:
  `impl<U: Display> Tr<i32> for S<U>` returns false for `S<bool>`, true for
  `S<i32>`; the inverse `Tr<bool>` returns true for `S<i32>` and false for
  `S<bool>`; all remain E0304-free.
- M7R7-2: expected trait-method substitution now excludes the method's own
  generic names, so a method generic that shadows an enclosing trait parameter
  is not rewritten by the trait argument. Both same-name and alpha-renamed
  forms are accepted consistently; regression added.

The owner-approved typed-model boundary is unchanged; source-level
generics/traits/closures remain explicitly deferred and no completeness is
claimed.

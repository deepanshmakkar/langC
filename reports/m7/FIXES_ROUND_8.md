# M7 round-8 fixes

Independent reviewer `del_mwjgaumt_ugco` returned NEEDS_CHANGES on hash
`385eb76b5bb5812f501d200de5bdc634d56df3990271d2b2c6dec652ede0effe`
(0 critical, 2 major, 1 minor). Full review: `REVIEW_ROUND_8.md`.

- M7R8-1: method generics were alpha-renamed by bare name, so a method generic
  colliding with an impl parameter corrupted trait-method comparison. Both
  expected and provided methods are now freshened in an isolated namespace
  (`$mN`) before comparisons/substitution; expected trait parameters are
  substituted only after freshening, and provided methods receive only `Self`.
  Regressions cover the three probe cases: `f<T>->T` rejected, `f<N>->T`
  accepted, `f<N>->N` rejected; the earlier shadow fixture remains clean.
- M7R8-2: method resolution substituted method parameters before matching, so
  an impl parameter name could rewrite a method generic. Resolution now
  freshens method generics per candidate, matches into copied bindings, checks
  all method generics are bound, and substitutes results from that map. Same
  and alpha-renamed methods resolve identically for trait and inherent
  associated calls (`S<i32>.g(bool)` and `S::<i32>::new(bool)`).
- M7R8-3: duplicate method type parameters are now E0202; regression
  `fn f<T,T>` added. `fn f<T>` remains accepted.

The owner-approved typed-model boundary is unchanged; source-level
generics/traits/closures remain explicitly deferred and no completeness is
claimed.

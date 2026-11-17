# M7 round-6 fixes

Independent reviewer `del_mwje4nqt_jbeq` returned NEEDS_CHANGES on hash
`4c6e8a57c2d79354f050c5881ad247b77657fe7303a64c03ee8aa0ac036f30a8`
(0 critical, 1 major, 1 minor). Full review: `REVIEW_ROUND_6.md`.

- M7R6-1: `check()` substituted trait parameters into the provided impl method
  as well as the expected trait method, hiding a mismatch when a trait and impl
  parameter share a name. It now applies trait substitutions only to the
  expected method and only `Self` to the provided method, then alpha-compares.
  Regression: `impl<U> Tr<i32> for S<U>` with `f(U)->U` diagnoses E0304 while
  `f(i32)->i32` remains clean; the valid same-name `impl<T> Tr<T> for S`
  fixture still resolves i32 and rejects bool.
- M7R6-2: added alpha-renamed negative cases for differing arity, bound and
  result type. The positive alpha case remains E0304-free; each negative case
  diagnoses E0304.

Scope remains the owner-approved typed-model engine boundary. Source-level
generics/traits/closures are still explicitly deferred in `TRACEABILITY.md`;
no source completeness is claimed.

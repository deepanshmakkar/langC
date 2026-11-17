# M7 round-5 fixes

Independent reviewer `del_mwi4lek4_wfwv` returned NEEDS_CHANGES on hash
`37726efbed72ab574de294f247dec75436deeb1f18ca93866a5b4aebeaa283a1`
(0 critical, 3 major, 0 minor). Full review: `REVIEW_ROUND_5.md`.

- M7R5-1: trait-parameter names no longer alias impl parameter bindings during
  method lookup. Trait declarations may share a parameter name with the impl;
  method arguments bind the impl parameter to the concrete argument. Regression
  added in `testMethodGenericsAssociatedAndTraitBounds`: same-name
  `trait Tr<T>` / `impl<T: Display> Tr<T> for S` resolves `f(i32)` to
  `i32 -> i32`, rejects `bool`, and keeps `check`/`implementsTrait` behavior.
- M7R5-2: `sameSignature` compares method generics modulo alpha-renaming,
  mapping type parameters positionally and substituting parameters/results
  before comparison. Regression: trait `f<M: Display>` vs impl `f<N: Display>`
  has no E0304; different arity/bounds still fail.
- M7R5-3: declaration-time trait-argument bounds can be proven from the
  enclosing impl's parameter bounds and a matching generic bound impl. The
  valid `impl<T: Display> Tr<Wrapper<T>> for R` with
  `impl<T: Display> Display for Wrapper<T>` is accepted; removing the
  `Display` impl still diagnoses E0304. Unresolved parameters are never treated
  as automatically satisfied.

The owner-approved typed-model boundary remains unchanged. Source-level
generics/traits/closures remain explicitly deferred in `TRACEABILITY.md`; no
source completeness is claimed.

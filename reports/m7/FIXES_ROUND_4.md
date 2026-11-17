# M7 round-4 fixes

Independent reviewer `del_mwi30a4d_yev2` returned NEEDS_CHANGES on hash
`0c6ceb0020724eb4e730a85bdf623136727f8841340bde486285a3891d9b83f7`
(0 critical, 8 major, 1 minor). Full review: `REVIEW_ROUND_4.md`.

- M7R4-1: `matches` now returns the committed substitution map; inherent and
  trait method signatures substitute method type parameters as well as
  `Self`/impl parameters. Regression: `testMethodGenericsAssociatedAndTraitBounds`
  (`g` returns `i32 -> i32`).
- M7R4-2: `resolveAssociated` now checks impl and method bounds, binds method
  generics with `matchType`, and substitutes the committed map. Regression:
  associated `new` accepts `i32`, rejects `bool`, returns concrete `S`.
- M7R4-3: `matchType` compares `closure_needs_drop` as well as captures and
  capability. Regression: closure impl selection distinguishes drop flags.
- M7R4-4: `dropImplShape` requires a safe method; unsafe `drop` is E0304 and is
  not implemented. Regression in `testLookupBoundsAndDropCoherence`.
- M7R4-5: `use()` diagnoses E0402 after `dropEnvironment()` for every capture,
  including Copy/non-drop captures. Regression: `testCopyCaptureUseAfterDropRejected`.
- M7R4-6: impl parameters appearing only in trait arguments are bound with
  `matchType` before bounds. The initial regression used different trait/impl
  parameter names (`U` vs `T`); the same-name form was still broken and is
  corrected in round 5 (`FIXES_ROUND_5.md`).
- M7R4-7: closure test count is now true: 24 defined and called tests, including
  the Copy-capture use-after-drop regression.
- M7R4-8: `REVIEW_ROUND_3.md` restored from the independent reviewer output.
- M7R4-9: trait declaration parameter bounds are checked at impl declaration and
  in `implementsTrait`/method lookup. Regression: `impl Tr<bool> for S` with
  `trait Tr<U: Display>` is E0304 and does not implement; `Tr<i32>` remains valid.

The owner-approved typed-model boundary is unchanged. Source frontend support
for generics, traits and closures remains explicitly deferred in
`TRACEABILITY.md`; no source-level completeness is claimed.

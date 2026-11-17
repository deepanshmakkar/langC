# M7 round-11 fixes

Independent reviewer `del_mwjlb2ln_9apc` returned NEEDS_CHANGES on hash
`4cbfc4dca6c1134c2c26a2eedab0f0455296bc5c0979cab998f5f0250e0d8e1e`
(0 critical, 0 major, 1 minor). Full review: `REVIEW_ROUND_11.md`.

- M7R11-1: the `user_drop` Copy-bound regression was non-discriminating: the
  fixture lacked a valid Drop impl, so an unrelated missing-Drop E0304 made
  the assertion pass even if structural Copy accepted user-Drop types. The
  fixture now declares the builtin `Drop` trait and a valid generic
  `impl Drop for S<T>` with `drop(&mut self) -> Unit`, and asserts exactly
  one E0304. If structural user-Drop rejection is removed, the diagnostic
  count becomes zero and the test fails.

The owner-approved typed-model boundary is unchanged; source-level
generics/traits/closures remain explicitly deferred and no completeness is
claimed.

# M7 round-10 fixes

Independent reviewer `del_mwjjbik9_4mex` returned NEEDS_CHANGES on hash
`06d77a793a0aebee6526201e745e9ee29b8df98760863eb6fe216fa58893e484`
(0 critical, 0 major, 2 minor). Full review: `REVIEW_ROUND_10.md`.

- M7R10-1: a builtin `Copy` bound on a structured nominal trait argument was
  rejected because structural Copy saw the struct's `T` field as an
  unconstrained parameter. Impl trait-argument validation now proves
  `Copy` structurally under the enclosing impl's declared per-parameter
  bounds, recursing through fields/enum payloads/arrays; undeclared or
  user-Drop types still fail. Regression covers
  `impl<T: Copy> Tr<S<T>> for S<T>` clean, without `T: Copy` E0304, and
  `S` with `user_drop` E0304.
- M7R10-2: removed the remaining no-op trait-parameter erase loop from
  `check()`; the fix report now matches the code.

The owner-approved typed-model boundary is unchanged; source-level
generics/traits/closures remain explicitly deferred and no completeness is
claimed.

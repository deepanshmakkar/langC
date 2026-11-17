# M7 round-2 fixes (superseded in part by round 3)

These were the initial corrections for M7R2-1..10. Round 3 found that
M7R2-2, M7R2-4, M7R2-5 and M7R2-7 were incomplete; see
`FIXES_ROUND_3.md` for the corrected behavior and tests. Do not read this
file as a claim that all round-2 findings were closed.

# M7 round-2 fixes

Independent reviewer `del_mwhxz9qk_ht26` returned NEEDS_CHANGES on reviewed
staged hash `265993899097177f9636f13e1652c1b115eed6e925f458280dcb45e71580512d`.
Full review: `REVIEW_ROUND_2.md`.

- M7R2-1: capturing closure types now carry capture/drop flags; `isCopy` is
  false for capturing closures and `needsDrop` reflects captured values.
- M7R2-2: generic impl parameters are matched and substituted for method
  lookup; the test checks `S<i32>` accepts `i32` and rejects `bool`.
- M7R2-3: `Self` is legal in method signatures and substituted from the
  receiver; trait/impl signatures are compared after substitution.
- M7R2-4: generic `Drop` impls for local nominal types are accepted and
  `implementsTrait(..., "Drop")` matches the generic impl.
- M7R2-5: trait type arguments are stored, arity/type checked, substituted into
  expected methods, compared for overlap and exposed to `implementsTrait`.
- M7R2-6: duplicate capture names produce one E0408, one state and one drop.
- M7R2-7: malformed `Drop` impls do not satisfy `implementsTrait`.
- M7R2-8: tests added for exact depth 64/65 and code size 8192/8193, generic
  impls/Self/trait args/generic Drop, capturing closure copy/drop, malformed
  types and duplicate capture state/drop.
- M7R2-9: malformed reference/array types are diagnosed, not dereferenced out
  of range; `typeName` is total.
- M7R2-10: implementation and review-request counts/wording updated to
  `18 generic tests`, `22 closure tests`.

Current boundary remains the owner-approved typed-model engine; source
frontend integration is deferred in `TRACEABILITY.md` and not claimed complete.

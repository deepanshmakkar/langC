# M8 fixes — owner decisions round 10/11

- R8-02: enum payload result is a pointer to the declared non-unit field; unit payload yields no result. Proof must identify the storage and variant, be produced by a dominating `enum.tag` comparison feeding a successful guard, and match a dominating `enum.make`; forged/mismatched proofs reject. Raw stores, mem* and calls invalidate descriptor state.
- R8-06: `renameValues` is now in-place: it constructs SSA from explicit definition-site values, rewrites uses after definitions (including definition blocks), and runs the verifier. Edge-indexed phi inputs remain in the Phi model.
- R8-01: Store added to descriptor invalidation; entry descriptor join excluded; load element/mutability checks.
- R8-03: unit-field extract yields no result; enum.make payload/tag arity checked; copy/move freshness/overlap remain partial.
- R8-07: aggregate/FatRef hidden-sret calls and returns allowed.
- Docs: owner decisions recorded in SCOPE.md/PROJECT_LEDGER.md.

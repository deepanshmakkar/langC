# M5 review round 2 — fixes

Verdict reviewed: `reports/m5/REVIEW_ROUND_2.md` (NEEDS_CHANGES, 0 critical / 1 major / 4 minor).

- M5-15: MIR lowering now assigns canonical local ids and sets `mutable_binding=false` for every source local/parameter in the accepted subset. `testLoweredBindingsImmutable` lowers a HIR `let` and asserts the MIR local is immutable; `testImmutableWriteKinds` covers E0409 for ConstInt, Copy, Binary, Call and Move.
- M5-16: state carries a `destroyed` origin. E0402 labels a destroyed origin “value destroyed here” and a move origin “value moved here”; E0401 messages distinguish moved/uninitialized, attach the move-origin label for `{U,M}`, and E0402 joins name moved predecessor edges. Tests assert exact destroyed label, `{U,M}` message/label and moved-predecessor note.
- M5-17: `hasProjection` rejects non-local roots and projections on StorageLive/StorageDead/Drop/DropIf (E0403 in the checker, runtime error for malformed MIR). `validateFunction` checks canonical local ids, parameter metadata and whole-local storage/drop places; the post-elaboration verifier rejects projected places. `testProjectedDropRejected` covers the rejection.
- M5-18: tests now parameterize E0409 across all five write kinds, cover destroyed and moved-origin diagnostics, exact predecessor notes, projected drop rejection, lowering mutability and temp drop tracking.
- M5-19: `addTemporary` pushes an `{U}` state entry and copies `needs_drop`/`mutable_binding` from the source; `testOverwriteAfterRead` asserts the overwrite temp is a distinct needs-drop local tracked through the inserted Move.

Verification: debug build, `langc_ownership_tests`, clang-tidy and `ctest --preset debug` 15/15 pass; full gate regenerated in `reports/m5/`.

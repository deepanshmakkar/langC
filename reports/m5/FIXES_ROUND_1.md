# M5 review round 1 — fixes

Verdict reviewed: `reports/m5/REVIEW_ROUND_1.md` (NEEDS_CHANGES, 2 critical / 4 major / 8 minor).

All findings addressed in the staged diff:

- M5-01: `checkBlock` checks `Branch.condition` and `Return.value` with `requireRead`.
- M5-02: elaboration marks a needs-drop return value moved before inserting exit drops.
- M5-03: overwrite writes are evaluated into a temporary before the old destination is dropped; move overwrite drops first and self-move is skipped.
- M5-04: newly reachable successors are enqueued even when the first state equals the all-U initial out.
- M5-05: `requireWrite` covers every write kind, not only `Move`; `E0409` for initialized/moved immutable locals.
- M5-06: state records the move span; `E0402` carries a "value moved here" label, and maybe-initialized `E0401` names incoming predecessor blocks that are not definitely initialized.
- M5-07: `DropFlag{local, parameter_initialized}` descriptors are reported; `DropIfInitialized` remains the logical predicate over that flag.
- M5-08: conditional-drop transfer preserves `U` and `M` (`{U,I} -> {U,M}`).
- M5-09: place roots include local/global/static, and projections include field/constants/dynamic index/shared/mutable/raw deref. This milestone still rejects non-local roots and projections at the move diagnostic boundary; full place lowering begins with M6.
- M5-10: `verifyDropCoverage` checks elaborated reachable CFGs for canonical ids/ranges, live `StorageLive`, missing drops before overwrite/StorageDead/return, unconditional drop of non-`{I}`, and conditional drop without an initialized path.
- M5-11: unit tests add branch/return reads, return-value move, overwrite-after-read, immutable non-move writes, conditional-drop state, move origin span, drop flags and predecessor notes, plus missing-drop verification.
- M5-12: M4 verification no longer rejects uninitialized reads; source-range validation remains. HIR/MIR functions carry their file and driver diagnostics use it.
- M5-13: block ids must equal their vector position; invalid drop/storage/terminator operands are rejected by validation or reported.
- M5-14: `StorageLive`/`StorageDead` use `dest_place`; tests and simulator updated.

Verification: debug build passes; `langc_ownership_tests` passes; `ctest --preset debug` 15/15. Full gate regenerated in `reports/m5/`.

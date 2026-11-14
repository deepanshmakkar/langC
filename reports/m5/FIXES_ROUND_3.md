# M5 review round 3 — fixes

Verdict reviewed: `reports/m5/REVIEW_ROUND_3.md` (NEEDS_CHANGES, 0 critical / 0 major / 4 minor).

- M5-15: parameter lowering now constructs `MirLocal` fields explicitly and keeps `mutable_binding=false`; `testLoweredBindingsImmutable` lowers a real `HirParameter`, overwrites it, and asserts the immutable flag, exact E0409 message and span.
- M5-16: E0401 emits the “initialized on only some paths” note only when an initialized predecessor exists; `{U,M}` instead says “moved on only some incoming paths”. E0402 joins now add one note per moved/destroyed predecessor with its exact span. Tests assert destroyed span, exact `{U,M}` message/notes, exact move note and a move+drop join with both origins.
- M5-17: validation checks parameter metadata in both directions, validates storage/drop whole-local ids centrally, and guards the verifier’s local index. Parameter tests now register their parameters; malformed parameter metadata and out-of-range StorageDead are rejected.
- M5-18: added negative tests with exact exception text for StorageLive-on-live, conditional drop without an initialized path, and missing drop before overwrite; exact span/note assertions added; duplicate `testImmutableWrites` removed. The unconditional-Drop verifier branch remains defense-in-depth because the checker rejects the same state first; this is not counted as independently covered.

Verification: debug build, `langc_ownership_tests`, clang-tidy and `ctest --preset debug` 15/15 pass; full gate regenerated in `reports/m5/`.

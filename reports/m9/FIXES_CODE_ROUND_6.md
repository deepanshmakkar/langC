# M9 round-6 review fixes

Verdict under repair: `reports/m9/REVIEW_CODE_ROUND_6.md` (NEEDS_CHANGES, 0 CRITICAL, 0 MAJOR, 3 MINOR). The reviewer independently confirmed the diff hash, the 15-program O0 identity, trap preservation, contract-name self-check, DCE rhs marking and evidence counts.

| finding | fix | evidence |
|---|---|---|
| F1 MINOR verifier accepted a unit-typed call result | `verify` now rejects a `Call` with `dest != kNoValue` and `type == unit` (`SSA unit-typed call cannot produce a value`); resultless void calls stay legal. Mutation fixture added, plus a positive fixture asserting a void call verifies and survives O1 | `src/ssa/ssa.cpp`, `tests/unit/ssa_opt_test.cpp` `testVerifierRejectsBrokenIr` |
| F2 MINOR round-5 mutation claim wrong | corrected: without the require the fixture is rejected by the fallback `SSA use of undefined value`, so the substring assertion aborts; the malformed program is not accepted | `reports/m9/FIXES_CODE_ROUND_5.md` |
| F3 MINOR round-4 mutation claim stale in the R4-3 row | both the finding row and the mutation paragraph now say that removing the entry guard breaks the loop test, while disabling `mergeBlocks` passes it and fails `testSccpFoldsBranchAndBlocks` | `reports/m9/FIXES_CODE_ROUND_4.md` |

Mutation check: the fixture appends a unit-typed call whose destination is an in-range, otherwise unused unit value, so with the guard disabled the program is accepted and the suite aborts with `verifier accepted broken IR: unit-typed call cannot produce a value` (red). The void-call fixture keeps the positive path covered.

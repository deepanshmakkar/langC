# M9 round-7 review fixes

Verdict under repair: `reports/m9/REVIEW_CODE_ROUND_7.md` (NEEDS_CHANGES, 0 CRITICAL, 0 MAJOR, 2 MINOR). The reviewer independently confirmed the diff hash, 15-program O0 identity, trap preservation at O1, resultless-instruction rejection, determinism, dumps, a real void call, and evidence counts.

| finding | fix | evidence |
|---|---|---|
| F1 MINOR stale mutation claim in the R4-3 row while round 6 claimed it was fixed | the row now states that removing the `mergeBlocks` entry guard breaks `testMergeKeepsLoopEntry`, while disabling `mergeBlocks` passes it and is caught by `testSccpFoldsBranchAndBlocks`; the mutation paragraph says the same thing. `grep -n merge reports/m9/FIXES_CODE_ROUND_4.md` yields one consistent statement | `reports/m9/FIXES_CODE_ROUND_4.md:9,13`, `reports/m9/FIXES_CODE_ROUND_6.md` |
| F2 MINOR unit-call fixture was doubly invalid | the fixture now appends a call whose destination is an in-range, unused `unit` value instead of overwriting an existing instruction, so only the new rule can reject it. With the guard disabled the program verifies and the suite aborts with `verifier accepted broken IR: unit-typed call cannot produce a value`; with the guard present it is rejected with that message | `tests/unit/ssa_opt_test.cpp` `testVerifierRejectsBrokenIr` |

Mutation check: disabling the unit-call guard now yields acceptance of a well-formed program (`verifier accepted broken IR`), which is the isolation the reviewer asked for; the previous fixture only proved rejection for an unrelated reason.

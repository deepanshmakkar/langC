# M9 round-5 review fixes

Verdict under repair: `reports/m9/REVIEW_CODE_ROUND_5.md` (NEEDS_CHANGES, 0 CRITICAL, 1 MAJOR, 3 MINOR). Round-4 findings R4-1, R4-2, R4-4, R4-5 were verified resolved; R4-3's guard was verified, its mutation claim was wrong (corrected in FIXES_CODE_ROUND_4.md).

| finding | fix | evidence |
|---|---|---|
| F1 MAJOR verifier accepted a value-producing instruction without a result, then DCE deleted a live trap operand | `verify` now rejects `dest == kNoValue` for `ConstInt`, `ConstBool`, `Unary`, `Binary`, `Cast`: `SSA value-producing instruction requires a result`. DCE also marks `rhs` defensively for every may-trap instruction, and `replaceValue` refuses to rewrite the `kNoValue` sentinel | `src/ssa/ssa.cpp`, `src/ssa/opt.cpp`, `testVerifierRejectsBrokenIr` (`value-producing instruction requires a result`) |
| F2 MINOR SCCP contract named the deleted `testSccpFoldsConstantBranch` | contract now names `testSccpFoldsBranchAndBlocks`, `testSccpFoldsEqualArmPhi`, `testSccpKeepsEdgelessComparisonBranch`, `testParamPhiIsNotFolded`; `testContractsDeclared` parses every declared name and asserts it exists in the suite, so a stale name fails | `src/ssa/opt.cpp`, `tests/unit/ssa_opt_test.cpp` |
| F3 MINOR round-4 mutation claim wrong | report corrected: removing the entry guard breaks `testMergeKeepsLoopEntry`; disabling `mergeBlocks` still passes that test (it asserts preservation) but fails `testSccpFoldsBranchAndBlocks` | `reports/m9/FIXES_CODE_ROUND_4.md` |
| F4 MINOR combine could rewrite `kNoValue` | `replaceValue` returns immediately on `from == kNoValue` with a comment; resultless instructions are now also rejected by the verifier, so the path is unreachable | `src/ssa/opt.cpp` |

Mutation checks: removing the new verifier require makes `testVerifierRejectsBrokenIr` fail: the fixture is then rejected by the fallback `SSA use of undefined value` instead of the specific diagnostic, so the substring assertion aborts; removing the `replaceValue` sentinel guard reintroduces sentinel rewriting on any resultless identity that slips through.

MILESTONE: M9 (round 6)
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 3
FINDINGS: F1 `src/ssa/ssa.cpp:357-362`; F2 `reports/m9/FIXES_CODE_ROUND_5.md:12`; F3 `reports/m9/FIXES_CODE_ROUND_4.md:9`
EVIDENCE: `reports/m9/M9.diff` (sha256 `1080e71d…`) + regenerated diff; `reports/m9/{checks.tsv,test_counts.tsv,opt_vs_baseline.tsv,gate.out,logs/}`; probes `/tmp/agents/m9/p/{probe.cpp,phi_probe.cpp}`, mutation logs `/tmp/agents/m9/**`; independent runs below.

Findings

**F1 — MINOR — verifier still accepts a call result of type `unit`**
- Where: `src/ssa/ssa.cpp:357-362` (new requirement enumerates ConstInt/ConstBool/Unary/Binary/Cast; `Call` is excluded, and the `Call` type check at `src/ssa/ssa.cpp:412` only compares against the callee result).
- Spec: 03 §2.3 `unit has no SSA value` (`spec/.../03_IR_AND_OPTIMIZATION_SPEC.md:29`, `:71`, `:207`); §6 forbids wrong result types.
- Evidence/probe: `/tmp/agents/m9/q/q.cpp` builds `%1 = call side()` with `side()->unit`; `ssa::verify` **accepted**, `opt::optimize` at O1 returned ok (`passes=0`). Pre-existing M8 behaviour, not introduced by the M9 hunks, and unreachable from `ssa::build` (resultless MIR keeps `dest == kNoValue`), so it is hardening, not a live crash.
- Correction: extend the new guard, e.g. `if (inst.kind == SsaInst::Kind::Call && inst.dest != kNoValue && inst.type == sema::TypeKind::Unit) throw std::runtime_error("SSA unit-typed call cannot produce a value");` (void calls with `dest == kNoValue` must stay legal).
- Acceptance: new `expect_reject` mutation in `tests/unit/ssa_opt_test.cpp` `testVerifierRejectsBrokenIr` with that message; the void-call fixture still verifies and survives O1; suite + 15-program O0 identity unchanged.

**F2 — MINOR — round-5 fix report states a mutation result that does not hold**
- Where: `reports/m9/FIXES_CODE_ROUND_5.md:12`: “removing the new verifier require makes `testVerifierRejectsBrokenIr` fail (the malformed program is accepted)”.
- Spec: 03 §8 (pass/verification evidence must be accurate); round-5 F3 acceptance (“mutation claims match actual probe results”).
- Evidence/probe: in the scratch tree, deleting the `src/ssa/ssa.cpp:357-362` block rebuilds fine but the suite aborts with `expected 'value-producing instruction requires a result', got 'SSA use of undefined value'` — the fixture is still rejected (by use-before-def), not accepted. Only the round-5 *probe* program (resultless, unused Add) is accepted without the require. The test does fail on removal, so the fix is load-bearing, but the stated mechanism (and round-5’s “why the test missed F1”) is wrong.
- Correction: replace the parenthetical with the observed diagnostic, or add a dedicated resultless-instruction fixture that only the new rule can reject.
- Acceptance: mutation rerun recorded with the actual message; sentence updated.

**F3 — MINOR — round-4 mutation claim still stale in the R4-3 row (round-5 F3 only half-resolved)**
- Where: `reports/m9/FIXES_CODE_ROUND_4.md:9` (“removing the `mergeBlocks` entry guard or the merge changes makes the test fail”, evidence `testMergeKeepsLoopEntry`) contradicts the corrected paragraph at `reports/m9/FIXES_CODE_ROUND_4.md:13`.
- Spec: 03 §8 evidence accuracy; round-5 F3 acceptance.
- Evidence/probe: making `mergeBlocks` a no-op leaves `testMergeKeepsLoopEntry` passing (rc 0); the full suite fails at `tests/unit/ssa_opt_test.cpp:336` `program.functions[0].blocks.size() == 1` in `testSccpFoldsBranchAndBlocks`. Entry-guard removal does fail. Exactly as `:13` says.
- Correction: align the `:9` row with `:13` (guard removal breaks the loop test; merge removal is caught by the SCCP test).
- Acceptance: no remaining claim in the file that merge removal fails the loop fixture; grep “merge” yields one consistent statement.

Independently verified (all re-run by me)
- Diff integrity: regenerated with the six exclusions → 3810 lines, sha256 `1080e71d132c6223df370a363aa13af9922982357d4a6946c6dc31d8a1d34b00`, byte-identical to `reports/m9/M9.diff` and `M9.diff.sha256`; base `efcb244c70c86827420db4ff7c72aec0e0386507`; `git status -uall` = 31 `A ` + 3 `M ` staged, 0 untracked.
- Build/test: `cmake --build --preset debug` rc 0; `build/debug/langc_ssa_opt_tests` rc 0; in the M9-applied scratch tree `ctest --preset debug` 20/20 rc 0, differential “all corpus programs agree between O0 and O1” rc 0; O0 IR byte-identical to an `efcb244` build for all 15 programs (fails=0); all 15 `opt_vs_baseline.tsv` IR sizes and exit statuses reproduced exactly.
- F1: the malformed resultless program is rejected deterministically with `SSA value-producing instruction requires a result`; all five kinds rejected; no DCE `SSA use of undefined value`; void `Call` accepted and survives O1; DCE keeps the `rhs` of a dead may-trap add. DCE `rhs` marking at `src/ssa/opt.cpp:817` is reachable (only the rhs is marked, `dest` worklist is empty).
- F2: replacing the contract name with the deleted `testSccpFoldsConstantBranch` aborts at `tests/unit/ssa_opt_test.cpp:256` (`existing.count(name) == 1`); all 20 declared names exist in the hardcoded set.
- F4: `replaceValue` guard present at `src/ssa/opt.cpp:193`; removing it leaves the suite green (guard is defence-in-depth, path unreachable after F1) — F4 resolved as documented.
- Traps at O1 exit 132: overflow, `1/0`, `%0`, `-INT_MIN`, `INT_MIN/-1`, `INT_MIN%-1`, dead traps, `-(-INT_MIN)`; dead-branch trap elided (0 at both levels). Phi `[param, const]` and self-referential entry phi terminate; dead phi valid; GVN does not merge sibling `mul` but merges the dominated one; permuted ids and stale predecessors rejected; dumps show exactly 8 stages; repeat runs identical.
- Evidence counts: `checks.tsv` 92/92 PASS (2 expected exit 2), `test_counts.tsv` 9 configurations × 20/20; every row has a non-empty log; `gate.out` 0 failures.

Residual risk: SCCP has no executable-edge tracking (documented deviation in `M9_IMPLEMENTATION.md`; sound, less precise); source language has no loops, so merge/loop paths are covered only by unit fixtures; `replaceValue`’s sentinel guard has no direct test.

Not covered: I did not re-run all nine compiler configurations myself (trusted `test_counts.tsv`/logs) or clang-tidy from scratch; `fuzz`/performance under load untouched. Risk: small, the cross-compiler matrix is the only evidence layer not independently reproduced.
MILESTONE: M9
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 2  MINOR: 3
FINDINGS: M9-R4-1 (tests/unit/ssa_opt_test.cpp:650), M9-R4-2 (tests/unit/ssa_opt_test.cpp:686), M9-R4-3 (tests/unit/ssa_opt_test.cpp:462), M9-R4-4 (src/ssa/ssa.cpp:264), M9-R4-5 (reports/m9/run_checks.sh:132)
EVIDENCE: reports/m9/{M9.diff,M9.diff.sha256,checks.tsv,test_counts.tsv,opt_vs_baseline.tsv,run_checks.sh,logs}; probes in `/tmp/agents/m9rev4` (probe.cpp, ir2/*.ll)

## Independently confirmed (no finding)

- Diff integrity: HEAD `efcb244c70c86827420db4ff7c72aec0e0386507`; regenerated frozen diff with the stated exclusions is byte-identical to `reports/m9/M9.diff`; sha256 `fdc82afd…3f05` matches `M9.diff.sha256`; no untracked files.
- O0 IR is byte-identical to a scratch base build from `efcb244` for all 15 programs (9 M4 corpus + 6 workloads).
- O1 exit statuses and emitted IR byte sizes match `reports/m9/opt_vs_baseline.tsv` exactly (e.g. `bool_if` 531→355 status 7, `const_branch` 578→356 status 11, `fold_chain` 898→356 status 32, `dead_trap` 450→429 status 132, `dup_expr` 783→741 status 9).
- Trap preservation at O1: dead div/rem-by-zero, dead `INT_MAX+1`, `INT_MIN / -1`, `INT_MIN % -1`, `(1/0)*0`, double negation of `INT_MIN` all exit 132; a trap behind a constant-false branch is removed with the unreachable arm (exit 5), which is correct.
- Determinism: two O1 `fold_chain` IR emissions and pass dumps are identical.
- Valid builder-style loops are accepted and preserved; the `mergeBlocks` entry guard does not corrupt valid loop IR.
- Evidence counts are internally consistent: `checks.tsv` has 91 PASS rows / 0 FAIL, `test_counts.tsv` has 9 configurations × 20 tests, `logs/` has 92 non-empty logs, `gate.out` reports 0 failures. The 9 ctest runs could not be rerun in this read-only checkout; I reran the ASan, UBSan and ASan+UBSan optimizer binaries directly (all rc 0).
- Round-3 findings 1, 2, 5 (out-of-bounds path), 7, 8, 9, 10 and 12 are resolved with concrete evidence. Finding 6 is only partly resolved.

## Findings

### M9-R4-1 — MAJOR — SCCP test still does not test SCCP or pin the documented deviation

`tests/unit/ssa_opt_test.cpp:650-684`: `testSccpFoldsConstantBranch` branches on a direct `constBool(1, true)` (:657), with `constInt(2,5)` in the true arm (:662) and `param+param` in the false arm (:663). It asserts full collapse to one block and a `const 5` (:678-681).

`constantFold` already folds a constant branch at `src/ssa/opt.cpp:483-505`, then `cfg-prune`/`cfg-merge` perform the same collapse. The test therefore passes if the `sccp` stage is removed entirely; it cannot fail for an SCCP regression. It also passes if SCCP is changed to executable-edge tracking, so it does not pin the deviation as required by round-3 finding 3. The test is evidence for the pipeline, not for SCCP.

The deviation statement is not honest: `reports/m9/M9_IMPLEMENTATION.md:107` says “the pipeline reaches the same fixed point an executable-edge lattice would” and :109-110 says the precision difference is not observable in final IR. Probe `/tmp/agents/m9rev4/sccp_probe.lang` (`let c: bool = 3 < 4; let x = if c {1} else {2}; if x == 1 {10} else {20}`) shows O1 final IR still contains `%v7 = icmp eq i32 %v4, %v4` and a live two-arm branch with a phi; an executable-edge lattice would fold it. The deviation is sound and precision-only, but the final IR differs.

Spec: `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:310` and §9.1 (executable-edge tracking), §8 (pass tests must exercise the pass).

Correction: add two tests. (a) An isolation test where only SCCP can fold: a diamond whose two arms both produce the same constant, a merge phi, then a branch on `phi == constant`; this must fail when `sccp` is removed. (b) A deviation test matching the probe, asserting the constant-comparison branch **remains**; this must fail if executable-edge tracking is implemented. Update `M9_IMPLEMENTATION.md:107-110` to state that value-only SCCP can leave a final branch that edge-tracking would remove.

Acceptance: test (a) fails with the `sccp` stage disabled; test (b) fails under an edge-tracking implementation; the document matches the probe result.

### M9-R4-2 — MAJOR — Instruction-combine test and contract still incomplete

`tests/unit/ssa_opt_test.cpp:686-759` covers `0+x`, `0*x`, `x*1` and the `(1/0)*0` trap case, but not `x+0`, `x-0`, or boolean `eq`/`ne`, all implemented at `src/ssa/opt.cpp:494-586`. The test also never calls `verifyOk` after optimization; a rewrite that produced an undefined value would still satisfy the `count_binary` assertion.

`src/ssa/opt.cpp:48` still describes the contract as only “Local algebraic identities (x+0, x-0, x*1, x*0)”, omitting `0+x`, `0*x` and boolean equality. `reports/m9/FIXES_CODE_ROUND_3.md:10` claims the test covers `x+0` and `x-0`, and that the contract text lists exactly the implemented identities; both claims are false. `reports/m9/M9_IMPLEMENTATION.md:65` claims `testInstructionCombineIdentities` covers “every implemented identity”.

Spec: `03_IR_AND_OPTIMIZATION_SPEC.md` §8 (contract must name real tests) and §9.1 (rewrite-family coverage).

Correction: add `x+0`, `x-0`, `true==x`/`x==true`, `false!=x`/`x!=false` cases; add `verifyOk(program)`; update the contract text at `src/ssa/opt.cpp:48`; correct the two report claims.

Acceptance: each implemented identity has a case that fails if that rewrite is removed; the optimized program verifies; the contract text matches the code.

### M9-R4-3 — MINOR — `testMergeKeepsLoopEntry` is vacuous; round-3 finding 11 is not verified

`tests/unit/ssa_opt_test.cpp:462-487` builds block 2 with phi incoming `{{2,2}}` while its actual predecessor is block 1. The verifier rejects it (`SSA phi has non-predecessor`), as my probe reproduces. The test catches any exception (:478-483) and then only asserts `optimized.entry < optimized.blocks.size()` (:484); it does not verify the optimized program or exercise `mergeBlocks`. The fixture contains no backedge or self-loop.

The guard code at `src/ssa/opt.cpp:761` (`target == function.entry`) and :768 (self-phi skip) works on my valid loop probes, but the committed test proves nothing. `reports/m9/FIXES_CODE_ROUND_3.md:17` claims it “builds loop IR and asserts the entry stays valid”; that is inaccurate.

Spec: `03_IR_AND_OPTIMIZATION_SPEC.md` §9.1 (CFG simplification tests).

Correction: use a verifier-valid loop fixture (entry as header with a backedge, or a valid parameter-controlled loop) and assert `verifyOk` after optimization and that the entry remains defined; optionally a self-phi at the header. The test must fail if the entry guard is removed.

Acceptance: fixture verifies before optimization; optimized program verifies; entry is preserved; removing the guard makes the test fail.

### M9-R4-4 — MINOR — Verifier still accepts non-index block IDs, which every pass assumes

`src/ssa/ssa.cpp:264` comments “Block ids are index keys for every later table”, but the new checks at :265-278 only reject out-of-range and duplicate IDs. A function whose vector positions carry IDs `2,0,1` with `entry=2` is accepted by `verify`. My probe then shows `optimize(..., verify_each_pass=true)` throwing `SSA use of undefined value`, and with verification disabled it returns a one-block function whose `return %v0` has no definition.

`src/ssa/ssa.cpp:280-290` and :424-455 index `reachable[entry]`, `successors(blocks[current])` and `dominators[block.id]`; `src/ssa/opt.cpp:150`, :132-146 and :224-264 explicitly assume `id == index`. This is latent for the current builder (which always emits index-aligned IDs), but it is a verifier trust-boundary gap.

Spec: `03_IR_AND_OPTIMIZATION_SPEC.md` §6 and §4 (deterministic rejection of malformed block IDs).

Correction: either enforce `block.id == vector index` in `verify`, or index all verifier/pass tables by position and maintain an explicit id→position map. Add a mutation for a permuted-ID function.

Acceptance: the permuted-ID probe is rejected deterministically; no verifier-accepted program can be optimized into an undefined-value IR.

### M9-R4-5 — MINOR — Gate diff integrity can miss untracked source and only checks the index for whitespace

`reports/m9/run_checks.sh:136` regenerates `git diff HEAD`, which does not include untracked files. A new untracked `.cpp/.h` referenced by a tracked CMake change would not appear in `M9.diff`, while `format-check` would still inspect it. `run_checks.sh:132` runs `git diff --cached --check`, so worktree-only whitespace errors are not covered by that row (the added-line trailing-space row covers only spaces, not tabs).

Current tree has zero untracked files and the diff matches, so this is a process risk, not a present stale diff.

Spec/process: `AGENTS.md` milestone loop (exact reviewed diff) and evidence quality.

Correction: add a gate assertion that `git ls-files --others --exclude-standard '*.cpp' '*.h' '*.hpp'` is empty, and use `git diff HEAD --check` (or compare worktree to index) for the whitespace check.

Acceptance: the gate fails if an untracked source file exists or if a tracked source has worktree-only whitespace errors.

## Verdict basis

Two round-3 MAJOR findings (SCCP test/deviation evidence, combine test/contract) remain unresolved, and the merge-guard test added for round-3 finding 11 is invalid. The implementation is behaviorally sound in my probes; the blockers are test/evidence correctness and contract/document accuracy. No owner decision is required.
VERDICT: NEEDS_CHANGES
MILESTONE: M9
CRITICAL: 0  MAJOR: 1  MINOR: 3

## Findings

### F1 — MAJOR — Value-producing instruction without a result is accepted, then DCE deletes a live trap operand
- **Where:** `src/ssa/ssa.cpp:355` (definition only when `dest != kNoValue`; `Cast`/`Unary`/`Binary` checks at `:369`, `:378`, `:384` never require a destination) and `src/ssa/opt.cpp:819` (DCE may-trap root marks `arguments`, `lhs`, and `dest`, but not `rhs`; `rhs` is only reached through the `dest` worklist at `src/ssa/opt.cpp:881`).
- **Spec:** 03 §2.3/§3 (“result value(s)”), §6 verifier must reject invalid IR, §9.1 DCE preserves traps and their operands.
- **Evidence/probe:** Built a verifier-valid function: parameter 0 `i32`; `Cast dest=1 lhs=0`; `Binary Add dest=kNoValue lhs=0 rhs=1`; `Return 0`. `verify` accepts (`VERIFY_OK`); `opt::optimize(O1)` throws `SSA use of undefined value` because DCE removes the resultless `Cast` while the may-trap `Add` remains. Reproducer compiled against `build/debug/liblangc_ssa.a` et al. No repository files changed.
- **Correction:** In `verify`, reject `dest == kNoValue` for value-producing kinds (`ConstInt`, `ConstBool`, `Unary`, `Binary`, `Cast`) with a deterministic message. Also defensively mark both `lhs` and `rhs` for every `mayTrap(inst)` in `dce`. Add a negative verifier test and a DCE regression test.
- **Acceptance:** The probe either fails verification with a stable diagnostic or `optimize` returns successfully; `langc_ssa_opt_tests` and the round-4 mutation/corpus checks still pass.

### F2 — MINOR — SCCP contract names a deleted test
- **Where:** `src/ssa/opt.cpp:35` — `"testSccpFoldsConstantBranch"` is still listed. That test was removed in round 4 (`reports/m9/FIXES_CODE_ROUND_4.md:7`). `testContractsDeclared` (`tests/unit/ssa_opt_test.cpp:217`) only checks strings are non-empty.
- **Spec:** 03 §8 requires each pass to declare its unit tests.
- **Evidence/probe:** `grep -n testSccpFoldsConstantBranch src/ssa/opt.cpp` → only `:35`; no such test exists in `tests/unit/ssa_opt_test.cpp`.
- **Correction:** Replace with real tests, e.g. `testSccpFoldsEqualArmPhi`, `testSccpKeepsEdgelessComparisonBranch`, `testSccpFoldsBranchAndBlocks`, `testParamPhiIsNotFolded`; optionally assert each declared name exists.
- **Acceptance:** Contract lists only existing tests; a test catches a stale name.

### F3 — MINOR — Round-4 report’s merge-removal mutation claim is false
- **Where:** `reports/m9/FIXES_CODE_ROUND_4.md:13` claims “removing the entry guard or the merge itself breaks `testMergeKeepsLoopEntry`”.
- **Spec:** 03 §8/§9.1 evidence accuracy for pass tests.
- **Evidence/probe:** Making `mergeBlocks` a no-op (`return false;`) and running only `testMergeKeepsLoopEntry` gives `test_rc=0` — the fixture asserts loop validity, not that a merge happened. Removing the entry guard does fail (`terminate ... what(): SSA entry block out of range`). Disabling merge makes the full suite fail earlier at `tests/unit/ssa_opt_test.cpp:300` (`testSccpFoldsBranchAndBlocks`), not at the loop test.
- **Correction:** Correct the mutation claim to “removing the entry guard breaks it; disabling merge still passes because the test checks preservation” or add a positive merge assertion/test.
- **Acceptance:** Report mutation table matches actual probe results.

### F4 — MINOR — `instructionCombine` can rewrite the `kNoValue` sentinel
- **Where:** `src/ssa/opt.cpp:542` and `:563` call `replaceValue(function, inst.dest, ...)` without checking `inst.dest == kNoValue`. For a resultless `0+x`, `x+0`, or `x*1`, this calls `replaceValue(kNoValue, operand)` and rewrites every absent-field sentinel in the function. GVN (`:926`) and SCCP (`:638`) correctly skip resultless instructions.
- **Spec:** 03 §9.1 local rewrites must be type/opcode aware; §8 pass postconditions.
- **Evidence/probe:** Source trace; no verifier-observable failure was produced today because current consumers ignore those sentinel fields, but it violates the IR invariant. F1’s verifier rejection would make it unreachable; a defensive guard is still warranted.
- **Correction:** Skip `inst.dest == kNoValue` for `Binary` identities, and/or assert `from != kNoValue` in `replaceValue`.
- **Acceptance:** Unit test with a resultless identity shows no sentinel mutation (or verifier rejects the input first).

## Round-4 findings — independently verified
- **R4-1 resolved:** disabling SCCP (no-op body) → `testSccpFoldsEqualArmPhi` fails at `tests/unit/ssa_opt_test.cpp:689` (`!compare_left`). Unmutated suite passes; `testSccpKeepsEdgelessComparisonBranch` is present and pins the surviving branch. `testSccpFoldsConstantBranch` is gone; only the stale contract reference remains (F2).
- **R4-2 resolved:** disabling the right-identity rewrite → fails at `:779`; disabling boolean eq/ne folding → fails at `:818`; both `x+0`/`x-0` cases verify after optimization.
- **R4-3 resolved for the guard:** removing `target == function.entry` → focused loop test aborts with `SSA entry block out of range`. Merge-removal claim is inaccurate (F3).
- **R4-4 resolved:** independent probe rejects permuted ids with `SSA block id must match its position` and stale predecessors with `SSA stale predecessor list`; disabling the position check makes `testVerifierRejectsBrokenIr` fail.
- **R4-5 resolved:** in a scratch git repo, the exact gate commands return nonzero for an untracked `.cpp` and for `git diff HEAD --check` trailing whitespace.

## Independent verification
- **Diff integrity:** HEAD `efcb244c70c86827420db4ff7c72aec0e0386507`; regenerated diff with the six exclusions is byte-identical to `reports/m9/M9.diff`; sha256 `bf969c71ddb5b974151657a06a59e529abc50d2a1d6f0c5ba1aa33be90061b67` matches; `git status --porcelain -uall` shows 0 untracked files.
- **Build/tests:** `cmake --build --preset debug` succeeds; `langc_ssa_opt_tests` returns 0.
- **O0 identity:** base `efcb244` vs current, 9 `tests/m4/corpus` + 6 `reports/m9/workloads` = 15 programs: `O0_COMPARE total=15 diffs=0`, byte-identical LLVM IR.
- **Traps at O1:** `INT_MAX+1`, `INT_MIN%-1`, `INT_MIN/-1`, `-INT_MIN`, dead overflow chain, trap in a constant-folded true branch, and dead trap arm all preserve O0 status (`132/132` or `5/5`). `differential` script: all corpus programs agree, rc 0. Note: expression-statement probe had a language error (`E0701`), unrelated.
- **Determinism/dumps:** two O1 runs produce identical IR and dumps for all workloads (`diffs=0`); `--dump-passes` emits 8 stages, including `;; after sccp (m9.sccp.1)` and `;; after dce (m9.dce.1)`.
- **Measurements:** all 15 rows match `reports/m9/opt_vs_baseline.tsv` for O0/O1 IR bytes, exit status, and release executable bytes (0 mismatches). Debug `langc` shows larger executables only because `reports/m9/measure_opt.sh` measures the release preset (`:3`, default `build/release/langc`); IR/status still matched. `opt_ differential.sh` rc 0.
- **Evidence counts:** `reports/m9/checks.tsv` = 92 rows, 92 PASS, 0 non-PASS; `test_counts.tsv` = 9 configurations, all 20/20; 93 non-empty log files (one extra benign); `gate.out` ends `M9 checks: 0 failure(s)`; repo `git diff HEAD --check` passes; staged modifications are the M9 change set, no untracked files.
- No repository files were modified; builds/probes were confined to throwaway `/home/debianuser` sandboxes.

Residual risk: F1’s malformed IR is not currently emitted by `ssa::build` (it always assigns a destination), so end-to-end source compilation is unaffected; the defect is at the verifier/optimizer API boundary and is still actionable under spec §6/§8.
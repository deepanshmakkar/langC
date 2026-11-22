**MILESTONE: M9**
**VERDICT: PASS**
**CRITICAL: 0  MAJOR: 0  MINOR: 0**
**FINDINGS: NONE**
**EVIDENCE:** `reports/m9/M9.diff` (regenerated, 3971 lines, sha256 `457358cf17b988d19846c2f68bf2e89b54a9c156bdd00f5597af91704ac1fc1c`), base `efcb244c70c86827420db4ff7c72aec0e0386507`, 0 untracked; `reports/m9/{checks.tsv,test_counts.tsv,opt_vs_baseline.tsv,gate.out}`; probes reproduced below.

## Verified independently

**Diff and scope**
- Regenerated with the six exclusions; byte-identical to `reports/m9/M9.diff` and `M9.diff.sha256`; working tree unchanged.
- 36 files, 3631 insertions/7 deletions. No changes to typed IR or the frontend; only `src/ssa/ssa.cpp` verifier hardening, the new optimizer, driver flags, and tests/reports. D04 records the project-SSA boundary at `research/DECISION_LOG.md:52-69`.

**Round-7 findings**
- F1 resolved: `reports/m9/FIXES_CODE_ROUND_4.md:9,13` now consistently state that removing the merge entry guard fails `testMergeKeepsLoopEntry`, while disabling `mergeBlocks` is caught by `testSccpFoldsBranchAndBlocks`.
- F2 resolved: `tests/unit/ssa_opt_test.cpp:679-692` appends a well-formed call whose destination is an in-range unused `Unit` value and adds the callee declaration. Guard removed → suite aborts with `verifier accepted broken IR: unit-typed call cannot produce a value`; guard present → exact `SSA unit-typed call cannot produce a value`.
- `reports/m9/FIXES_CODE_ROUND_6.md:11` mutation sentence matches the current fixture.
- Entry-guard mutation: `SSA entry block out of range`; merge-disabled: assertion at `tests/unit/ssa_opt_test.cpp:336` in `testSccpFoldsBranchAndBlocks`.

**Behavior and diagnostics**
- Unit suite `20/20` (clang debug scratch build; `cmake --build --preset debug` equivalent).
- Resultless value-producing instructions reject with `SSA value-producing instruction requires a result`; permuted ids → `SSA block id must match its position`; stale predecessors → `SSA stale predecessor list`.
- Trap checks at O1: overflow, `/0`, `%0`, `INT_MIN/-1`, `INT_MIN%-1`, `INT_MIN` negation, `-INT_MIN`, and dead traps all exit 132; dead traps/operands retained. Constant branches fold correctly.
- `phi[param,const]` terminates and verifies; dead phi retained; GVN does not merge sibling `mul` but merges a dominated `add`.
- O0 IR byte-identical to a base `efcb244` build for all 15 corpus/workload programs (`15/15`).
- O1 statuses equal O0 on 23 trap/dead/fold programs and the 15-program differential.
- `--dump-passes` emits exactly 8 stages (`sccp`…`cfg-prune-final`) with unique M9 contract versions.
- Repeated runs are byte-identical.
- Real void call: `fn side() -> unit { let x: i32 = 1 + 2; }` builds at O0/O1; O1 keeps `call void @langc_fn_side()` and removes the dead pure add.

**Evidence honesty**
- `reports/m9/checks.tsv`: 92/92 PASS; `gate.out`: `M9 checks: 0 failure(s)`.
- `reports/m9/test_counts.tsv`: 9 configurations × 20/20.
- `reports/m9/opt_vs_baseline.tsv`: all 15 IR sizes and exit statuses reproduced; release executable sizes reproduced on samples. `run_ms` is wall-clock noise and is explicitly labeled non-primary.

## Residual risks (non-blocking, no corrective action requested)
- **SCCP executable-edge tracking** is not implemented; `src/ssa/opt.cpp:581` uses a value-only lattice. This is a documented precision-only deviation with a semantic-equivalence argument and targeted tests (`reports/m9/M9_IMPLEMENTATION.md:93-112`), accepted in prior rounds.
- `--dump-passes` prints after-stage IR only (`src/ssa/opt.cpp:1190-1195`); spec §8’s “before/after IR dumps” is satisfied at stage boundaries/initial O0 output, but not with a separate pre-stage dump.
- `replaceValue`’s `kNoValue` guard still lacks a direct mutation test; it is defense-in-depth.
- I did not rerun every `checks.tsv` row or all nine configurations from scratch; the saved logs and the key rows were inspected/reproduced. No repository files were modified.
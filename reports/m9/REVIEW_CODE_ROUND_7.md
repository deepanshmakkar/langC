**MILESTONE: M9**
**VERDICT: NEEDS_CHANGES**
**CRITICAL: 0  MAJOR: 0  MINOR: 2**
FINDINGS: F1 `reports/m9/FIXES_CODE_ROUND_4.md:9`; F2 `tests/unit/ssa_opt_test.cpp:686`
EVIDENCE: probe logs inline below; implementer saves as `reports/m9/REVIEW_CODE_ROUND_7.md`

## Findings

**F1 — MINOR — round-6 F3 not fixed: stale mutation claim, and the fixing report says it was fixed**
- Where: `reports/m9/FIXES_CODE_ROUND_4.md:9` — "removing the `mergeBlocks` entry guard or the merge changes makes the test fail" — contradicts `reports/m9/FIXES_CODE_ROUND_4.md:13` ("disabling `mergeBlocks` still passes it, since it checks preservation, but fails `testSccpFoldsBranchAndBlocks`"). `reports/m9/FIXES_CODE_ROUND_6.md:9` claims "the row now says …"; the row at `:9` is byte-for-byte unchanged.
- Spec: 03 §8 (pass/verification evidence must be accurate); round-6 F3 acceptance "no remaining claim … grep 'merge' yields one consistent statement".
- Probe: inserted `return false;` at top of `mergeBlocks` (`src/ssa/opt.cpp:752`) — suite aborts at `tests/unit/ssa_opt_test.cpp:336` (`blocks.size() == 1`, `testSccpFoldsBranchAndBlocks`). `testMergeKeepsLoopEntry` (`tests/unit/ssa_opt_test.cpp:498-518`) asserts only entry preservation and runs later (`main():1013` vs `:1005`), so a merge no-op cannot fail it. Entry-guard removal does fail it. Exactly as `:13` says.
- Correction: rewrite `:9` to the `:13` wording; correct `FIXES_CODE_ROUND_6.md:9` to point at the paragraph correction actually made (or make the row edit); record the re-run mutation result.
- Acceptance: `grep -n merge reports/m9/FIXES_CODE_ROUND_4.md` yields one consistent statement; disabling `mergeBlocks` is attributed only to `testSccpFoldsBranchAndBlocks`; `FIXES_CODE_ROUND_6.md` claims match the diff. (Optional: a one-line gate grep would keep this from regressing.)

**F2 — MINOR — unit-call fixture is doubly invalid, so it does not isolate the new rule**
- Where: `tests/unit/ssa_opt_test.cpp:686` (`inst.dest = 999`), fixture `:679-690`.
- Spec: 03 §8 (unit tests must evidence the verifier property), §6 (value ids/types validated).
- Probe: same call with an in-range Unit slot (`dest=2`, `values[2]=Unit`) is rejected only by the new guard; with the guard deleted that well-formed program is **accepted** (`VERIFY_ACCEPTED_CALL_WITH_UNIT_DEST`). With `dest=999`, deleting the guard yields `SSA destination out of range` (mutation red, matches `FIXES_CODE_ROUND_6.md:11`), so the test proves "rejected for some reason with the right message", not that a well-formed unit-dest call is rejected.
- Correction: point `dest` at an existing `Unit` value (and ensure nothing else uses it), keeping the expected message.
- Acceptance: with the guard removed the fixture is accepted (no throw); with the guard present suite green; all other fixtures unchanged.

## Verified independently (no defect)

- **Diff integrity**: regenerated with the six exclusions → 3905 lines, sha256 `f6784fb09904a9a4ad3e6d8b5f698ee41e444c84e60579aac8b57bb67e473975` = `reports/m9/M9.diff` = `reports/m9/M9.diff.sha256`; base `efcb244`; 0 untracked (`git status --porcelain -uall`); worktree unchanged after review.
- **R6-F1**: guard `src/ssa/ssa.cpp:363-366`; in-range and out-of-range fixtures both rejected with `SSA unit-typed call cannot produce a value`; void call verifies at O0 and survives O1; deletion mutation aborts with the documented expected/got pair. Builder never emits unit-dest calls (`src/mir/mir.cpp:236-240`), and all 15 corpus/workload O0 IRs are unchanged, so the rule cannot reject real lowering output.
- **R6-F2**: `reports/m9/FIXES_CODE_ROUND_5.md:12` now matches the mutation (`got 'SSA use of undefined value'`).
- **Probes**: resultless `ConstInt/ConstBool/Unary/Binary/Cast` all → `SSA value-producing instruction requires a result`; traps at O1 (overflow, `/0`, `%0`, `-INT_MIN`, `INT_MIN/-1`, `INT_MIN%-1`, `-(-INT_MIN)`, dead traps) exit 132, dead traps/operands retained; dead-branch trap elided, constant branch folded to 11; `phi[param,const]` terminates and verifies, dead phi kept; GVN keeps sibling `mul`, merges dominated add; permuted ids → `SSA block id must match its position`, stale preds → `SSA stale predecessor list`.
- **O0 identity**: rebuilt `efcb244` and compared `--emit=llvm-ir` for 9 M4 corpus + 6 M9 workloads: 15/15 byte-identical under `--opt=O0`.
- **Determinism / dumps**: repeated builds byte-identical; `--dump-passes` prints exactly 8 stages (`sccp`…`cfg-prune-final`) with contract versions.
- **Real void call**: `fn ping() -> unit { … }` + `ping();` compiles at O0/O1, IR contains `call void @langc_fn_ping()`, and O1 keeps it while deleting ping's dead pure add.
- **Evidence honesty**: `reports/m9/checks.tsv` 92/92 PASS (2 rows expected rc 2); `test_counts.tsv` 9 configs × 20/20; `reports/m9/opt_vs_baseline.tsv` reproduced byte-for-byte (IR sizes, exe sizes, both statuses) on all 15 rows; differential script and all 5 local build configs green.
- **Residual risk (documented, not blocking)**: SCCP lacks executable-edge tracking (`reports/m9/M9_IMPLEMENTATION.md` "SCCP deviation"; 03 §9.1 names edge tracking) — sound but less precise, already adjudicated in rounds 4–6; source corpus has no loops; `replaceValue`'s sentinel guard still has no direct test.

No repository files were modified; scratch work stayed under `/home/debianuser`.

Skipped: full re-run of every `checks.tsv` row (only differential, unit suites in 5 configs, baseline identity, determinism and dump checks were reproduced); risk: the remaining gate rows rest on the implementer's saved logs.
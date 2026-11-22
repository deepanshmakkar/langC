MILESTONE: M9
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 5  MINOR: 7

Confirmed independently (not findings):
- Frozen diff `reports/m9/M9.diff.sha256` = `647477b2f843dde084f5768f1b950a0cee70c670d398124ff1ce46d5200b843b`; regenerated from `HEAD` at `efcb244` and `cmp`-identical.
- All 15 M4/workload programs build and run at O0/O1; IR byte counts and exit statuses match `reports/m9/opt_vs_baseline.tsv` exactly.
- O0 LLVM IR is `cmp`-identical to a scratch base build from `efcb244` for all 15 programs.
- Round-1 probes now terminate/preserve behavior: `phi[param,const]` 657→657, status 0; dead `(1/0)*0` 524→429, status 132; dead traps 629→587, status 132; same-target-arm source 576→355, status 7; dead code after `return` 355→355, status 0.
- `--dump-passes` output is deterministic for `fold_chain`/`dup_expr`; the randomized generator is real (fixed seed, 200 programs, verify before/after every pass) and the four mutations are rejected, subject to the caveats below.
- Verifier does not reject valid builder output for the M4 corpus or the additional same-arm/dead-code probes.

## Findings

1. **MAJOR — Required round-2 review evidence is absent.**
   `reports/m9/REVIEW_CODE_ROUND_2.md` does not exist; only `reports/m9/REVIEW_CODE_ROUND_1.md` is present. `reports/m9/CODE_REVIEW_REQUEST.md:5` references it, and `reports/m9/FIXES_CODE_ROUND_2.md:3` calls it the “verdict under repair,” but R2-1 only archived round 1.
   Spec/process: `AGENTS.md` milestone loop step 4 requires the complete reviewer result to be saved.
   Probe: `read reports/m9/REVIEW_CODE_ROUND_2.md` → ENOENT; directory listing shows only round 1.
   Correction: save the full round-2 review result (verdict, counts, findings, evidence) and have the round-3 request reference it.
   Acceptance: file exists, matches the round-2 claims, and is present before the next review round.

2. **MAJOR — The 8 pipeline stage identities are not unique.**
   `src/ssa/opt.cpp:1141` and `src/ssa/opt.cpp:1145` both use `{"cfg-prune", removeUnreachable}`; both resolve to `m9.cfg.1` at `src/ssa/opt.cpp:51`. `reports/m9/M9_IMPLEMENTATION.md:37,41` show the same duplicate, and `reports/m9/run_checks.sh:85` checks only the `sccp` and `dce` headers.
   Spec: `03_IR_AND_OPTIMIZATION_SPEC.md` §8 requires a stable per-pass name/version and deterministic pass reporting.
   Probe: `fold_chain --opt=O1 --dump-passes` emits 8 headers, ending `cfg-prune (m9.cfg.1)` twice; failure text would be identical for either prune.
   Correction: give the final prune a distinct name/version (e.g. `cfg-prune-final`/`m9.cfg.3`), add its contract, and assert all 8 `(name,version)` pairs are unique.
   Acceptance: dump and forced-failure output contain 8 unique identities; `testDumpAndStats`/gate fail on any duplicate.

3. **MAJOR — The SCCP “infeasible edge” test is vacuous and does not pin under-folding.**
   `tests/unit/ssa_opt_test.cpp:547` branches on parameter `%v1` (`branch(fn, 0, 1, 1, 2)`), so both edges are executable. The phi joins `const 5` with `param + param`; any all-edge join yields `Overdefined`. The assertion at `tests/unit/ssa_opt_test.cpp:563` only checks that the `const 5` instruction (`dest 3`) still exists, which remains true even if the phi were folded to 5. `reports/m9/M9_IMPLEMENTATION.md:100` nevertheless says this test pins the deviation.
   Spec: `03_IR_AND_OPTIMIZATION_SPEC.md` §9.1 requires SCCP executable-edge tracking; the deviation must be demonstrated.
   Probe: read/run the test; it passes with both edges feasible and no assertion on the merge phi.
   Correction: use a constant-condition branch with an abandoned arm producing a different constant, and assert the merge phi remains a phi/non-constant (the result that differs from edge-tracking SCCP).
   Acceptance: test fails if SCCP is changed to executable-edge tracking, and passes only for the documented conservative behavior.

4. **MAJOR — The instruction-combine contract points at the wrong test and its rewrite family is untested.**
   `src/ssa/opt.cpp:44-50` declares the `tests` field as `testSccpFoldsBranchAndBlocks`, an SCCP test. The implementation also performs `0+x` and `0*x`, which the contract text at `src/ssa/opt.cpp:48` omits; `reports/m9/M9_IMPLEMENTATION.md:36` lists `neg(neg x)` while `:48` correctly says it is not combined. `tests/unit/ssa_opt_test.cpp:215-229` only asserts every contract field is non-empty and that there are 7 contracts; it never resolves the named tests or checks pipeline identity. No unit test covers `x+0`, `x-0`, `x*1`, `x*0`, `0+x`, or `0*x`; the randomized generator only has `Add(operand,0)` and `Multiply(param,param)`.
   Spec: §8 and §9.1 require each pass contract to name real tests and each rewrite family to have unit coverage.
   Probe: `langc_ssa_opt_tests` exits 0 despite the wrong test reference; `grep` confirms no combine-specific test.
   Correction: point the contract at a new `testInstructionCombineIdentities`, cover all implemented identities plus the trap-operand case, and make the contract text match the code.
   Acceptance: every listed contract test exists and exercises its pass; the new test fails on a broken identity rewrite.

5. **MAJOR — New verifier phi checks can index `predecessors` out of bounds for an invalid block id.**
   `src/ssa/ssa.cpp:316` and `:323` use `predecessors[block.id]`; the stale guard at `:302` checks `block.id < function.blocks.size()` only for the stale comparison. There is no validation that every `block.id` is in range or unique, and `:425` also indexes `reachable[block.id]`. A malformed function with `block.id >= blocks.size()` and a phi reads out of bounds instead of producing the deterministic verifier error required by §6. The mutation at `tests/unit/ssa_opt_test.cpp:536` uses `dest 999`, which is caught earlier by `src/ssa/ssa.cpp:290` as `SSA destination out of range`, so it does not cover this path.
   Spec: `03_IR_AND_OPTIMIZATION_SPEC.md` §6 / §4 (invalid block IDs must be rejected deterministically).
   Probe: construct a block with `id = 999`, one phi, and a 4-block function; line 316 indexes a 4-element vector.
   Correction: validate block ids and uniqueness before indexing (or index by loop position), and add a mutation for an out-of-range block id.
   Acceptance: verifier throws a deterministic block-id error; ASan/UBSan run is clean.

6. **MINOR — `M9_IMPLEMENTATION.md` is stale and self-contradictory.**
   `reports/m9/M9_IMPLEMENTATION.md:18` still shows the old `PassContract` fields without `postconditions`/`preserved`/`tests`; `:36` lists `neg(neg x)` and `0+x`; `:41` repeats the duplicate cfg-prune identity; `:63` claims “contract table completeness”; `:100` claims the SCCP test pins the deviation.
   Spec: §8 documentation/contract accuracy.
   Probe: compare against `include/langc/ssa/opt.h` and the current contract table.
   Correction: update the contract shape, rewrite list, pipeline identities, and SCCP evidence description.
   Acceptance: document matches code and test names exactly.

7. **MINOR — The mutation harness ignores the expected error and mislabels the undefined-operand case.**
   `tests/unit/ssa_opt_test.cpp:496-504` catches any exception and never checks `what`; `:531-537` creates `binary(999, Add, 998, 0)`, whose destination 999 is out of range, so `SSA destination out of range` is thrown before operand 998 is examined. The stated undefined-operand path is not tested, and a mutation rejected for an unrelated reason would still pass.
   Spec: §6 verifier tests should exercise the intended rejection.
   Probe: `src/ssa/ssa.cpp:290` precedes operand checking at `:358`.
   Correction: verify the unmutated program first; use an in-range destination with an undefined operand; assert the expected message.
   Acceptance: separate mutations fail for `destination out of range` and `undefined operand`, with exact-message checks.

8. **MINOR — The stale-predecessor check skips an empty cached list.**
   `src/ssa/ssa.cpp:302` requires `!block.predecessors.empty()`. A block with an empty cached list but non-empty computed predecessors is accepted, so a pass that clears rather than updates predecessors is not detected.
   Spec: §6 CFG predecessor consistency.
   Probe: static path; the comparison is entirely skipped for the empty-cache case.
   Correction: compare whenever the cached list is authoritative (or document that an empty list means “not maintained” and test that contract).
   Acceptance: a mutation setting `predecessors = {}` on a block with computed predecessors is rejected.

9. **MINOR — DCE unit coverage is narrower than `mayTrap`.**
   `testDeadTrapsSurvive` covers only division; `mayTrap` in `src/ssa/opt.cpp` includes `Neg`, `Add`, `Subtract`, `Multiply`, `Divide`, `Remainder`, and calls. The M4/workload corpus covers several cases, but the unit test does not pin all rewrite families.
   Spec: §9.1 requires unit tests per trap-preserving family.
   Probe: read `testDeadTrapsSurvive` and `mayTrap`.
   Correction: add dead/live cases for negation, add/sub/mul overflow, remainder, and calls.
   Acceptance: each `mayTrap` category has a positive and negative unit case.

10. **MINOR — The gate double-counts the same invariant binary.**
    `reports/m9/run_checks.sh:81-82` runs `build/debug/langc_ssa_opt_tests` for both `ssa-opt-tests` and `ssa-opt-invariants`. The randomized invariant test is inside that binary, but the second row is not an independent harness and inflates the evidence.
    Spec/process: `AGENTS.md` evidence quality.
    Probe: both command lines are identical.
    Correction: rename or remove the duplicate row, or add a separate randomized semantic/invariant harness.
    Acceptance: each gate row exercises a distinct check.

11. **MINOR — `mergeBlocks` has a latent entry-block/self-phi hazard.**
    `src/ssa/opt.cpp:742-788` can merge a `Jump` target that is `function.entry` when it has one predecessor (a loop backedge); `compactBlocks` at `src/ssa/opt.cpp:257` then sets `function.entry = remap[function.entry]`, which becomes `kNoValue`. A self-referential phi incoming is replaced by itself and then the phi is cleared. The current builder rejects loops (`src/ssa/ssa.cpp:48-54`), so this is not reachable from current source, but it is a latent correctness bug for loop IR.
    Spec: §9.1 CFG simplification / future loop support.
    Probe: static code path; no loop IR reaches O1 through the current builder.
    Correction: refuse to merge the entry/backedge target and skip self-referential phi values; add a loop IR unit test.
    Acceptance: optimizing a loop fixture leaves a valid entry and defined phi values.

12. **MINOR — The gate does not pin the frozen diff hash.**
    `reports/m9/run_checks.sh` has no `sha256sum -c reports/m9/M9.diff.sha256`, and `reports/m9/M9.diff` is git-ignored. A stale frozen diff can therefore pass the gate while the code changes.
    Process: review request requires the exact diff; `reports/m9/M9.diff.sha256` exists.
    Probe: `grep -n sha256 reports/m9/run_checks.sh` → none.
    Correction: verify the hash and regenerate/compare the diff in the gate.
    Acceptance: gate fails if `M9.diff` or its hash does not match the reviewed tree.

No repository files were modified during this review. No owner decision is required.
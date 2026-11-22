# M9 round-2 review fixes

Verdict under repair: `reports/m9/REVIEW_CODE_ROUND_2.md` (NEEDS_CHANGES, 0 CRITICAL, 2 MAJOR, 5 MINOR). The round-1 review is now archived verbatim as `reports/m9/REVIEW_CODE_ROUND_1.md`.

| finding | fix | evidence |
|---|---|---|
| R2-1 MAJOR round-1 review artifact missing | saved the round-1 reviewer output verbatim (trailing whitespace stripped) | `reports/m9/REVIEW_CODE_ROUND_1.md`, referenced from the round-2 request and this file |
| R2-2 MAJOR no randomized IR invariant tests | deterministic generator (`randomProgram`, `std::mt19937(20261122)`, chains of 1–3 diamonds with random constants/operators/phis) runs `verify` → `optimize(O1, verify_each_pass)` → `verify` over 200 programs; a mutation set (stale predecessor list, duplicate phi predecessor, duplicate value definition, undefined operand) must be rejected | `tests/unit/ssa_opt_test.cpp` `testRandomizedIrInvariants`, `testVerifierRejectsBrokenIr`; gate rows `ssa-opt-tests`, `ssa-opt-invariants` |
| R2-3 MINOR `PassContract` incomplete | added `postconditions`, `preserved`, `tests` fields; all contracts populated; `testContractsDeclared` asserts every field non-empty and exactly 7 contracts; the dump header prints the postcondition | `include/langc/ssa/opt.h`, `src/ssa/opt.cpp` contract table, `tests/unit/ssa_opt_test.cpp` |
| R2-4 MINOR combine contract/docs advertise missing rewrites; dead scan | Unary branch and its whole-function scan deleted; contract and `M9_IMPLEMENTATION.md` list only `x+0`, `x-0`, `x*1`, `x*0`; the `neg(neg)` row is gone and double negation is documented as deliberately not folded | `src/ssa/opt.cpp` `instructionCombine`, `reports/m9/M9_IMPLEMENTATION.md` |
| R2-5 MINOR cached predecessors unvalidated; duplicate phi predicates accepted | verifier compares the cached predecessor list (when non-empty) with the computed edges (`SSA stale predecessor list`) and rejects duplicate phi predecessor ids (`SSA phi has duplicate predecessor`); both covered by the mutation set | `src/ssa/ssa.cpp` |
| R2-6 MINOR SCCP lacks executable-edge tracking | recorded the deviation with a semantic-equivalence argument (the all-edge join is a conservative over-approximation, so only precision is lost, never soundness) and pinned the precision limit with a fixture: a phi constant only through an infeasible edge stays `Overdefined` | `reports/m9/M9_IMPLEMENTATION.md` "SCCP deviation", `testSccpFoldsConstantBranch` |
| R2-7 MINOR docs/evidence contradictions; indistinguishable stages | pipeline table now has 8 rows with distinct stage identities (`cfg-prune` m9.cfg.1, `cfg-merge` m9.cfg.2, plus the final prune); `dup_expr` corrected to 783 → 741 to match `opt_vs_baseline.tsv`; dumps and failure text carry name, version and postcondition | `reports/m9/M9_IMPLEMENTATION.md`, `src/ssa/opt.cpp` pipeline |

Non-blocking suggestions also applied: printer fixture documented as unverified (the verifier rejects same-target branches and there is a rejection test); per-stage verification now runs once per program instead of once per function; differential binaries are wrapped in `timeout 30`.

Gate: `bash reports/m9/run_checks.sh` → 0 failures, including the new `ssa-opt-invariants` row and 20 tests in nine configurations.

# M10b — round-3 review fixes

Review source: round 3 (REVIEW_CODE_ROUND_3.md), verdict NEEDS_CHANGES, 0 CRITICAL / 1 MAJOR / 3 MINOR.
Base commit `578c1ae`; work uncommitted.

| Finding | Fix | Location | Pin |
| --- | --- | --- | --- |
| M1 MAJOR the typed projection typed every `Store` as `Unit`, so `typed_ssa::fromSsa` + `verify` — which the driver runs after optimization — rejected every store-bearing program with `SSA store malformed` | the Store arm now sets `inst.type` to the accessed element type (`scalarFromSema(accessed)`), the same way `Load` does, which satisfies the typed rule `sameType(inst.type, pointee)` | `src/ssa/typed.cpp` Store projection | `testTypedProjectionAcceptsMemory` (scalar and aggregate slot programs: optimize at O2, `fromSsa`, `typed_ssa::verify`), mutant `store-projection-unit` |
| m1 MINOR verifier V4 indexed `value_class[inst.dest]` and wrote `alloca_slot[inst.dest]` before proving `dest` in range | added `SSA alloca destination out of range`, placed after the duplicate-slot check and before the `value_class` read | `src/ssa/ssa.cpp` V4 | `testVerifierMemoryRules` fixture "alloca destination out of range" (fresh slot, `dest == values.size()`), mutant `alloca-dest-range` |
| m2 MINOR proposal/ledger text disagreed with the shipped code (`allocas with no remaining use are erased`, `alloca [N x i8]` + byte GEP, "SROA only creates field slots that are accessed") and D08 still said 16 mutants | proposal now states that DCE never erases an alloca, describes the typed `alloca <slotType>` + zero store + field-index GEPs, and records that SROA creates one slot per field unconditionally (unused fields keep a dead alloca); D08 points at `mutations.log` with the current count | `reports/m10b/PROPOSAL.md`, `research/DECISION_LOG.md` | `grep -n "16 mutants" research/DECISION_LOG.md` returns nothing |
| m3 MINOR the clang-tidy row could not tell "clean" from "tool failed" (pipeline status came from `grep`) | the row now captures `xargs`/`clang-tidy` status first, fails on it, and additionally fails on any `error:` line; the per-file parallelism (8 at a time) is unchanged and preserves per-file analysis | `reports/m10b/run_checks.sh` | bogus-flag check: `clang-tidy --bogus-flag` → row exits non-zero; clean tree passes |

## Evidence after these fixes

- `./build/debug/langc_ssa_opt_tests` green (the binary runs every `run(...)` registered in its `main`; the gate's `ssa-opt-test-count` row pins registration), `langc_ssa_tests`, `langc_llvm_memory_tests` green.
- `reports/m10b/mutations.sh`: one `killed` line per mutant, 0 survivors, each entry naming its failing assertion.
- `reports/m10b/opt_differential.sh`: 16 workloads agree at O0/O1/O2; `reports/m10b/byte_equality.sh`: 48/48 per-level IR hashes equal to `578c1ae`.
- `reports/m10b/run_checks.sh`: regenerated gate including `ssa-opt-test-count` (registration check, no fixed number) and the status-aware clang-tidy row.

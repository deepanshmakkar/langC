# M10b — round-1 review fixes

Review source: review round 1 (REVIEW_CODE_ROUND_1.md), verdict NEEDS_CHANGES, 2 CRITICAL / 3 MAJOR / 3 MINOR.
Base commit `578c1ae`; work uncommitted. Every fix below is pinned by a test and a mutation.

| Finding | Fix | Location | Pin |
| --- | --- | --- | --- |
| F1 CRITICAL slot promotion tested dominance in the wrong direction | `dom[load.block][store.block]` with a comment that `dominators()` is indexed `dom[block][dominator]` | `src/ssa/opt.cpp` `slotPromote` | `testSlotPromoteAcrossBlocks` (promotes when the store block dominates), `testSlotPromoteRejectsLoadBeforeStore` (keeps memory when the load runs first), mutant `promote-dominance-reversed` |
| F2 CRITICAL aggregate slots promoted without field checks | promotion skips `slot.aggregate != kNoValue` (proposal §5.2(2): scalar slots only) | `src/ssa/opt.cpp` `slotPromote` | `testSlotPromoteDeclinesAggregate` (O1 keeps the load), mutant `promote-aggregate-allowed` |
| F3 MAJOR zero-initialized slots never materialized | the LLVM backend emits one `store <slot type> zeroinitializer` after each `alloca` (align = slot alignment) | `src/llvm/llvm_ir.cpp` | `tests/unit/llvm_memory_test.cpp` asserts two `zeroinitializer` stores (scalar + aggregate slot) and the gate row `m10b-clang-accepts-ir` compiles the emitted module |
| F4 MAJOR duplicate SSA names for two aggregate stores to one slot | aggregate-store GEP temporaries are named from a per-function counter (`%g0`, `%g1`, …) | `src/llvm/llvm_ir.cpp` | `llvm_memory_test.cpp` asserts `%g0` and `%g1`; `clang -x ir -c` accepts the module in the gate row |
| F5 MAJOR coverage gaps (no cross-block/aggregate/zero-init/LLVM cases; `ssa_test.cpp` untouched; thin mutants) | added the three promotion tests, `llvm_memory_test.cpp` (new target `langc_llvm_memory_tests`, registered with ctest), `ssa_test.cpp` now asserts exact diagnostics for all six legacy negatives (value class + effects declared in those fixtures), and mutations cover V1/V2/V3/V10/V11, promotion direction/aggregate, alias and zero-init | tests + `reports/m10b/mutations.sh` | `mutations.log`: 25 mutants, all killed |
| F6 MINOR verifier read `value_class[inst.address]` / `value_class[terminator.value]` before a bounds check | `require_defined` runs first in both places, so an out-of-range id is a diagnostic instead of UB | `src/ssa/ssa.cpp` | direct-verify fixtures in `testVerifierMemoryRules` (value-class table) plus the existing malformed-IR negatives; ASan/UBSan presets in the gate |
| F7 MINOR stale or false documentation | corrected executable-size claim (O0 differs from O1/O2 on four workloads, O1 == O2), `opt_differential.sh` path, zero-init sentence, `RESEARCH_RECORD` promotion preconditions and the dominance defect, Bool-slot `i1` deviation recorded in the proposal | `reports/m10b/*.md` | re-read in review round 2 |
| F8 MINOR `Alias` could not express `MustAlias` and `aliasOf` answered `MayAlias` for identical accesses | added `Alias::MustAlias`, returned when slot, offset and width agree | `include/langc/ssa/opt.h`, `src/ssa/opt.cpp` `aliasOf` | `testAliasModel` asserts Must/May/NoAlias rows; mutant `alias-must-may` |

## Evidence after the fixes

- `./build/debug/langc_ssa_opt_tests`, `./build/debug/langc_ssa_tests`, `./build/debug/langc_llvm_memory_tests`: rc 0.
- `reports/m10b/mutations.sh`: 25 mutants, 0 survivors (`reports/m10b/mutations.log`).
- `reports/m10b/opt_differential.sh`: all 16 workloads agree at O0/O1/O2.
- `reports/m10b/byte_equality.sh`: 48/48 per-level IR hashes equal to `578c1ae`.
- `reports/m10b/run_checks.sh`: regenerated full gate (see `reports/m10b/checks.tsv`), including the new `m10b-clang-accepts-ir` row.

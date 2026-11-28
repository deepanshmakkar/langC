# M10b — Fixes for round-4 review

Findings from `reports/m10b/REVIEW_CODE_ROUND_4.md` (0 critical, 0 major, 2 minor).

| Finding | Root cause | Fix | Pin |
| --- | --- | --- | --- |
| m1 — hand-typed counts drifted (`research/DECISION_LOG.md:104` said 27 mutants while the harness had 29; `reports/m10b/CODE_REVIEW_REQUEST.md:28` said 49 tests while the binary ran 55) | Numbers were maintained by hand in prose and in the gate | Counts are now derived wherever they can drift: the ledger reports the `grep -c killed` derivation instead of a number and the review request states "every declared test". (Round 5 replaced the count-only `ssa-opt-test-count` row with a name-set comparison, `ssa-opt-test-registration`, and added `mutation-count`.) | `reports/m10b/run_checks.sh` rows `ssa-opt-test-registration` and `mutation-count`; `mutations.log` line per mutant |
| m2 — Bool slots were unpinned: replacing `scalarFromSema(slot.element)` (`src/ssa/typed.cpp:2629`) or `llvmType(slot.element)` (`src/llvm/llvm_ir.cpp:76`) with `I32` survived the suite | No fixture used a Bool slot, a Bool/mixed aggregate field or a non-zero offset | `testTypedProjectionBoolAndMixed` projects a Bool slot and a `{i32, bool}` aggregate through O0 and O2 and verifies the typed model; `tests/unit/llvm_memory_test.cpp` now emits a Bool slot (`alloca i1`, `align 1`) and a mixed aggregate (`alloca { i32, i1 }`) and the gate compiles the module with `clang -x ir -c` | Mutants `bool-slot-typed` and `bool-slot-llvm` are both killed (`reports/m10b/mutations.log`) |

## Verification (executed)

- `cmake --build --preset debug` and `./build/debug/langc_ssa_opt_tests`, `./build/debug/langc_ssa_tests`,
  `./build/debug/langc_llvm_memory_tests` — green.
- `tests/unit/llvm_memory_test.cpp` output inspected: four `zeroinitializer` stores, `alloca i1`,
  `alloca { i32, i1 }`, unique `%g0`..`%g3` GEP temporaries; `clang -x ir -c` accepts the module.
- `reports/m10b/mutations.sh`: every mutant killed, including the two new Bool-slot mutants
  (`bool-slot-typed` → `FAILED testTypedProjectionBoolAndMixed: SSA store malformed`;
  `bool-slot-llvm` → assertion on `alloca i1`).
- `reports/m10b/run_checks.sh`: `ssa-opt-test-count` derives 56 registrations from 56 definitions.

## Limitations unchanged

Bool slots are IR-level fixtures: the source language still has no slot syntax, so the Bool path is
exercised through the typed projection and the LLVM emission, not through a source program.

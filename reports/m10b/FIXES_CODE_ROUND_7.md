# M10b round 7 — fixes

Round-7 verdict: NEEDS_CHANGES, 0 CRITICAL / 3 MAJOR / 5 MINOR.

Artifact-loss note: the round-7 reviewer's verdict file was not persisted into
`reports/m10b/` (searched the repository and the delegate output locations; no copy
exists). This file is the only round-7 record, so it carries the verdict, every finding
and its fix; nothing here was reconstructed after the fact. The round-8 reviewer must
re-derive the findings independently from the current diff rather than trusting this table.

| Finding | Correction | Where | Acceptance evidence |
| --- | --- | --- | --- |
| M1 V2/V9 acceptance fixtures missing | Added six fixtures to `testVerifierMemoryRules`: duplicate aggregate id, aggregate id out of range, scalar slot claiming an aggregate id, aggregate-sized slot without one, unused `Address`-class `ConstInt`, `Address` parameter | `tests/unit/ssa_opt_test.cpp` | each asserts its exact diagnostic; `no-class-closure` mutant killed |
| M2 no memory-IR execution differential | `langc_llvm_memory_tests` takes a level (`O0`/`O1`/`O2`) and now returns 9 only because an unwritten slot is zero-initialized (9 from the aggregate field + 0 from the unwritten slot); new gate row links each level against a C wrapper and requires stdout `9` | `tests/unit/llvm_memory_test.cpp`, `reports/m10b/run_checks.sh` row `m10b-memory-differential` | every level prints 9; deleting the zero-init store changes O0 output to garbage |
| M3 missing mutants | Added `no-class-closure`, `no-address-phi`, `gvn-merges-memory`, `inline-drops-class-copy`, `printer-hides-slot`, `call-unknown-not-thrown`, `call-duplicate-not-thrown`, `call-missing-not-thrown`; new fixtures `testGvnDoesNotMergeMemory` (diamond keeps blocks apart so the store cannot be forwarded) and the three call-effect diagnostics (the unknown-callee arm is exercised through `effectsFor` directly, because the verifier's effect loop cannot report it once `call_effects` lacks the callee) | `reports/m10b/mutations.sh`, `tests/unit/ssa_opt_test.cpp` | 39 mutants, 39 killed, 0 survivors (`reports/m10b/mutations.log`) |
| m1 `mutation-count` accepted symmetric shrinkage | Row now also compares the sorted call labels against `reports/m10b/mutation-labels.txt` | `reports/m10b/run_checks.sh` | deleting a harness line without updating the list fails the row |
| m2 duplicate gate row | `opt-contracts` no longer re-runs the test binary; it pins the seven `m10b.*` contract names in the implementation report | `reports/m10b/run_checks.sh` | rows run distinct commands |
| m3 alias-consumption claim false | Implementation and traceability now say the memory passes use `accessMayAlias` and that `aliasAnalysis` discards its answers (informational seam) | `reports/m10b/M10B_IMPLEMENTATION.md:51`, `reports/m10b/TRACEABILITY.md:13` | text matches the call graph (`src/ssa/opt.cpp:2306`, `:2336-2341`) |
| m4 effect message overstated | Masks are now named (`effectName`), so the message reads `… , Load: declared None expected ReadMemory` and `… calling callee, Call: declared None expected ReadMemory\|WriteMemory\|MayTrap\|UnknownExternal`; both are asserted as exact strings | `src/ssa/ssa.cpp`, `tests/unit/ssa_opt_test.cpp` | full-text assertions for a Load and a Call |
| m5 V-numbering drift / missing dominance rule | Implementation list renumbered to the proposal (V1 effects, V2 aggregate layout, V3 address validity including dominance, V4 slot shape, V5 access address, V6 width/bounds, V7 load typing, V8 store shape, V9 positions, V10 canonical layout clause, V11 call effect table) | `reports/m10b/M10B_IMPLEMENTATION.md:26-38` | numbering matches `reports/m10b/PROPOSAL.md` one-to-one |

Corrections to earlier records: `reports/m10b/FIXES_CODE_ROUND_6.md` F7 now holds
literally (masks are named), and its quoted text needed this round's `effectName`
change to become true.

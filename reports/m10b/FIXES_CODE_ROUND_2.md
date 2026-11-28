# M10b — round-2 review fixes

Review source: round 2 (REVIEW_CODE_ROUND_2.md), verdict NEEDS_CHANGES, 1 CRITICAL / 1 MAJOR / 4 MINOR.
Base commit `578c1ae`; work uncommitted.

| Finding | Fix | Location | Pin |
| --- | --- | --- | --- |
| C1 CRITICAL SCCP treated `Load`/`Alloca` as "not yet modelled" (state 0), so a load-derived phi arm contributed nothing and the phi collapsed to the constant arm | `evaluate` returns `Lattice{2, …}` (Overdefined) for `Load` and `Alloca`; state 0 now means only "kind not modelled", never "memory value" | `src/ssa/opt.cpp` `evaluate` | `testLoadValueIsNotFolded` (load + phi + add survive at O1; a folded add would prove the collapse), mutant `sccp-load-overdefined` |
| M1 MAJOR `dce` erased `Alloca`, leaving an Address value without an alloca (`SSA address values must be alloca results`) on valid IR | DCE never removes `Alloca` (it owns the slot and the zero-initialisation store) | `src/ssa/opt.cpp` `dce` | `testDceKeepsAlloca` (slot with no accesses survives O1 and verifies), mutant `dce-erases-alloca` |
| m1 MINOR stale counts and alias description in `M10B_IMPLEMENTATION.md` | §5 now states 54 tests and 27 mutants, the `alias` row lists `MustAlias`; new gate row `ssa-opt-test-count` derives the count from the source so the doc cannot drift silently | `reports/m10b/M10B_IMPLEMENTATION.md`, `reports/m10b/run_checks.sh` | gate row `ssa-opt-test-count` |
| m2 MINOR `mutations.log` did not show why a mutant died | the harness appends the first `Assertion`/`FAILED`/`terminate called` line (160 chars) to each `killed` entry | `reports/m10b/mutations.sh` | `reports/m10b/mutations.log`: 27 entries, each with `:: <assertion>` |
| m3 MINOR unreachable duplicate barrier loop in `loadLicm` | deleted; the surviving loop already treats `kNoValue` (a memory-writing call) and the load's own address as barriers | `src/ssa/opt.cpp` `loadLicm` | full gate + `no-load-licm` mutant still red |
| m4 MINOR worktree `checks.tsv` had fewer rows than the staged blob | the gate rewrites `checks.tsv`; the final run regenerates the full table and the file is staged after it, so the committed evidence is the complete one | `reports/m10b/checks.tsv` | final gate run |

## Evidence after these fixes

- `./build/debug/langc_ssa_opt_tests` green (54 tests); `langc_ssa_tests`, `langc_llvm_memory_tests` green.
- `reports/m10b/mutations.sh`: 27 mutants, 0 survivors, every entry names its failing assertion (`reports/m10b/mutations.log`).
- `reports/m10b/opt_differential.sh`: 16 workloads agree at O0/O1/O2.
- `reports/m10b/byte_equality.sh`: 48/48 per-level IR hashes equal to `578c1ae`.
- `reports/m10b/run_checks.sh`: regenerated gate, including the new count row.

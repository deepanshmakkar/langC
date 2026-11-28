# M10b code review — fixes for round 8

Review under repair (`/tmp/acp-delegate/del_mwyvw0kw_hbbq.out`; the reviewer's own copy at
`/dev/shm/m10b-review-8.md` did not survive its sandbox, so the verbatim text is in the delegate
output only): verdict `NEEDS_CHANGES`, 0 CRITICAL / 1 MAJOR / 5 MINOR.

| # | Finding (round 8) | Fix | Evidence |
| --- | --- | --- | --- |
| M1 MAJOR | randomized memory-IR evidence promised in `PROPOSAL.md:244-247` does not exist: `randomProgram` was scalar-only and every memory stage is O2-only, so six transformations had no randomized differential coverage (spec 03 §9.1, 03:298-299, 08:74-80) | added `randomMemoryProgram` + `testRandomizedMemoryInvariants` (`tests/unit/ssa_opt_test.cpp`): the diamond-chain generator now allocates one i32 slot, one bool slot and one two-field `{i32,i32}` aggregate slot in the entry block and emits field-exact loads/stores; access kinds 0-5 are forced in the first two arms plus 0-2 random extras per arm; the test runs 200 seeds through the full O2 pipeline with `verify_each_pass` and asserts `!generated.slots.empty()`, `countKind(Load) > 0`, `countKind(Store) > 0` and one access per slot | `./build/debug/langc_ssa_opt_tests` (new test registered; all debug/release/ASan/UBSan configurations in `reports/m10b/test_counts.tsv`); `M10B_IMPLEMENTATION.md` §5 bullet, `PROPOSAL.md` delivered-note, `RESEARCH_RECORD.md` round-8 refinement |
| m1 MINOR | two botched merge artifacts in the reviewed diff: `AGENTS.md:15` (duplicated reviewer sentence) and `AGENTS.md:21` (item 4 and 5 merged) | restored one sentence / two items; the OpenCode wording of the file is unchanged | `! grep -nE "specification\.- \|repository\.5\." AGENTS.md` |
| m2 MINOR | `m9.dce.1` contract (`src/ssa/opt.cpp:129-135`) did not mention the store root | postcondition now reads `all traps, calls, stores and terminators remain` and the argument names stores as roots with the 03:311-315 reference | `opt-contracts` gate row; contract table text |
| m3 MINOR | `m9.gvn.1` claimed "memory facts are not involved in this IR" while GVN skips Alloca/Load/Store | argument now says calls are never merged and alloca/load/store instructions are skipped (03:313) | `opt-contracts` gate row |
| m4 MINOR | `m10b.licm.2` precondition said "no write or call in the loop" while `loadLicm` permits stores to other addresses | precondition now reads "no store to the accessed address and no memory-writing call in the loop" | `opt-contracts` gate row; `testLoadLicmHoistsInvariantLoad` |
| m5 MINOR | the `alias` stage was a no-op: `aliasAnalysis` (`src/ssa/opt.cpp:2330-2347`) computed alias answers and discarded them, and the passes called the private helper `accessMayAlias` instead | the inert stage is gone. `aliasOf` is the analysis, called directly by `store-forward`, `load-cse`, `dse` and `load-licm` (`aliasOf(prior, load) != Alias::NoAlias`), `accessMayAlias` is folded into it and `aliasAnalysis` deleted. O2 is now 24 stages. `pipeline-O2.txt`, `M10B_IMPLEMENTATION.md` §4/§7, `TRACEABILITY.md`, `RESEARCH_RECORD.md` §3 and `PROPOSAL.md` (implementation note) agree. Emitted IR is unchanged | `opt-dump-contract-o2` gate row against the updated `reports/m10b/pipeline-O2.txt`; `alias-must-may` mutant still applies to the identical-access branch; 48/48 byte equality unchanged |

Not changed: no transformation semantics, no verification rules, no spec or `SCOPE.md` edits, no
M10a commit movement.

## Why dropping the `alias` stage instead of caching its answers

The proposal (§2.3 of the pass manager row, `PROPOSAL.md:127`) imagined alias facts held by the pass
manager with invalidation. In the delivered model an alias answer is a pure O(1) function of
`(slot, offset, width)` on two instructions: there is no fact set to memoize, so a stage could only
recompute the per-pair answers and throw them away — which is what the reviewed code did. Caching
would mean a side table plus invalidation hooks on every memory-changing stage, i.e. state that
cannot change a decision, which the round-8 finding and the project's minimal-change rule both
reject. The analysis is therefore a query, not a stage; the O2 pipeline loses one inert row and the
four memory rewrites now consume the documented analysis directly.

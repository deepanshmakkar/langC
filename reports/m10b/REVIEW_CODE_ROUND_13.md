I'll start by verifying the repository state and the frozen diff.MILESTONE: M10b  
VERDICT: NEEDS_CHANGES  
CRITICAL: 0  MAJOR: 0  MINOR: 2  
FINDINGS: M10b-R13-m1 (`reports/m10b/M10B_IMPLEMENTATION.md:36-37,41-43,56-57`); M10b-R13-m2 (`reports/m10b/RESEARCH_RECORD.md:123-124`)  
EVIDENCE: `reports/m10b/M10B.diff` + `.sha256`, `reports/m10b/checks.tsv`, `reports/m10b/logs/`, `reports/m10b/test_counts.tsv`, `reports/m10b/mutations.log`, `reports/m10b/byte_equality.tsv`, `reports/m10b/pipeline-O1.txt`, `reports/m10b/pipeline-O2.txt`, `reports/m10b/FIXES_CODE_ROUND_12.md`, `reports/m10b/M10B_IMPLEMENTATION.md`, `reports/m10b/PROPOSAL.md`, `src/ssa/ssa.cpp`, `src/ssa/opt.cpp`, `tests/unit/ssa_opt_test.cpp`

## Scope / diff integrity

- `reports/m10b/M10B.diff` SHA-256: `375b7bb918cb7c8d81a33eccbb5c2a159d9483496dcadd0dbf667868b846adf1`, matches `reports/m10b/M10B.diff.sha256`.
- The gate’s exact exclusion list piped to `cmp - reports/m10b/M10B.diff` → rc 0. Frozen file equals the working-tree diff.
- `HEAD` is `578c1ae2e359ecea3e21d21ee2c994c72f43ad3c`. No `spec/` or `SCOPE.md` changes (`grep` rc 1). No M11 implementation. `git diff --check HEAD` rc 0.

## Findings

| ID | Severity | Location | Defect | Spec / governing ref | Evidence | Correction | Acceptance check |
|---|---|---|---|---|---|---|---|
| M10b-R13-m1 | MINOR | `reports/m10b/M10B_IMPLEMENTATION.md:36-37` (V3), `:41-43` (V6), `:56-57` (V11) | The §2 verifier table still does not map 1:1 to the proposal and cites diagnostics that do not exist. V3 cites `SSA value used before definition`; that string exists nowhere. V6 says “aggregate slot exactly one canonical field” and cites `SSA aggregate access is not a field`, duplicating V11’s exact-field rule; the string does not exist. V11 repeats the exact-field rule and cites the same missing string. The real diagnostic is `SSA aggregate access is not an exact field` at `src/ssa/ssa.cpp:641`. V10 is correct (`SSA aggregate layout is not canonical` at `src/ssa/ssa.cpp:505`, `SSA slot aggregate layout mismatch` at `:548`), and V7 is correctly the type domain. This is the residual of round-12 F1. | `reports/m10b/PROPOSAL.md` §2.3 V3/V6/V11; the document’s own §2 claim of “one rule per row … each with its own diagnostic” | `src/ssa/ssa.cpp:835` `SSA use of undefined value`; `:839` `SSA value used outside its dominator`; `:842` `SSA use before definition in block`; `:641` `SSA aggregate access is not an exact field`; `tests/unit/ssa_opt_test.cpp:2367` uses “aggregate access is not an exact field”; `reports/m10b/mutations.sh:166` mutants `no-field-exact` with the exact text. `grep -n "SSA value used before definition\|SSA aggregate access is not a field" src include tests` returns only the doc lines. | V3 must list the three real `require_defined` messages. V6 must be limited to width/offset equality (power of two; scalar whole-slot; aggregate `offset == field.offset`, `width == field.byte_size`) and keep only `SSA scalar access must cover the whole slot`. V11 must keep the exact-field restriction with `SSA aggregate access is not an exact field`. | Every backticked `SSA ...` string in §2 either exists literally in `src/ssa/ssa.cpp` or is an explicit `<fn>`/`<callee>` template; V6 contains no “exact field” sentence; V11 cites the real exact-field diagnostic; `grep -n "is not a field" reports/m10b/M10B_IMPLEMENTATION.md` has no hits. |
| M10b-R13-m2 | MINOR | `reports/m10b/RESEARCH_RECORD.md:123-124` | The DSE guard-removal rationale still says “V8 admits no other overlapping access to one slot.” V8 is load/store typing; the no-overlap property is V5 (bounds), V6 (width) and V11 (exact field), exactly as corrected in `src/ssa/opt.cpp:2517`. This is the same stale rule reference round-12 F3 removed from `src/ssa/opt.cpp` and the implementation table. | `reports/m10b/PROPOSAL.md` §2.3 V5/V6/V11; `reports/m10b/M10B_IMPLEMENTATION.md:77` | `grep -n "V8 admits" reports/m10b` finds only this line; `src/ssa/opt.cpp:2517` says `V5/V6/V11`; `reports/m10b/pipeline-O2.txt` places `store-forward, load-cse, dse` in that order. | Replace `V8` with `V5/V6/V11` (or “V5/V6/V11 admit no other overlapping access”). | `grep -n "V8 admits" reports/m10b` returns nothing; the rationale matches `src/ssa/opt.cpp:2515-2518`. |

## Round-12 fix verification

| Round-12 finding | Status | Evidence |
|---|---|---|
| F1 — §2 rule-by-rule mapping and real diagnostics | **FAIL / residual m1** | V10 and V7 are correct, but V3, V6 and V11 still cite non-existent or duplicated diagnostics. |
| F2 — duplicate-entry fixture must pin the program-wide scan | **PASS** | `tests/unit/ssa_opt_test.cpp:2478-2485` uses `unused`, which has no call site; the only call is to `callee`. Independent probe in a scratch copy: removing the program-wide `if (declared[entry.function]) throw ...` and disabling only the `duplicated` assertion makes the suite fail at `tests/unit/ssa_opt_test.cpp:2485` with `rejects_with(uncalled_duplicate, "SSA duplicate effect declaration")`, rc 134. Restoring `ssa.cpp` gives rc 0. The fixture now tests the scan, not the per-call path. |
| F3 — DSE stage order and V5/V6/V11 | **PASS in the named files; m2 residual** | `src/ssa/opt.cpp:99-101` precondition, `:104-108` argument, `:2515-2518` comment; `reports/m10b/M10B_IMPLEMENTATION.md:77`; pipeline O2 order is `store-forward, load-cse, dse`. `RESEARCH_RECORD.md:124` still says V8. |
| F4 — “seventeen disable_check mutants” | **PASS** | `grep -cE '^disable_check ' reports/m10b/mutations.sh` = 17. |
| F5 — declaration-failure comment count | **PASS** | `tests/unit/ssa_opt_test.cpp:2422` says “Five declaration failures, four distinct diagnostics”; the block `:2423-2485` has 5 assertions and 4 distinct messages (`call to unknown function`, `duplicate effect declaration`, `has no effect declaration`, `function out of range`). |
| F6 — call_effects comment tag/rule, DECISION_LOG, TRACEABILITY | **PASS** | `src/ssa/ssa.cpp:382-386` is tagged `(V1)` and states that an uncalled function may have no entry and a call without one is rejected in `effectsFor` (`src/ssa/ssa.cpp:343`). `research/DECISION_LOG.md:113-120` makes no completeness claim. `TRACEABILITY.md:13` cites V1/V2/V4/V5/V6/V7/V8/V9/V10/V11 for Load/Store. |
| F7 — randomized-test wording | **PASS** | `TRACEABILITY.md:48`: “the drop counters prove the pipeline keeps rewriting memory, not that each pass fires.” |

## Checks run

| # | Command / check | Result | Exit |
|---|---|---|---|
| 1 | `sha256sum reports/m10b/M10B.diff` vs `.sha256` | Exact match | 0 |
| 2 | Gate exclusion-list `git diff HEAD ...` piped to `cmp - reports/m10b/M10B.diff` | `cmp_rc=0` | 0 |
| 3 | `git diff HEAD --name-only \| grep -E '^(spec/\|SCOPE\.md)'` | No matches | 1 (expected) |
| 4 | `git diff --check HEAD` | No whitespace errors | 0 |
| 5 | `awk` over `checks.tsv` + per-row log existence loop | `rows=102 bad=0 missing_logs=0` | 0 |
| 6 | `test_counts.tsv` | 9 configs × 21 tests, all 21/21 passed | 0 |
| 7 | `byte_equality.tsv` | 48 rows, 48 `yes` | 0 |
| 8 | `mutations.log` | 46 killed, 0 SURVIVED, 0 “no diagnostic captured” | 0 |
| 9 | `pipeline-O1.txt` / `pipeline-O2.txt` | 9 / 24 stages; match `src/ssa/opt.cpp:2825-2860` arrays | 0 |
| 10 | Scratch `cmake --preset debug` + `cmake --build build/debug -j14` | Built current tree | 0 |
| 11 | `./build/debug/langc_ssa_opt_tests` | Passed | 0 |
| 12 | F2 probe: remove program-wide duplicate scan, disable only called-duplicate assert | Failed at `uncalled_duplicate`, as required | 134 |
| 13 | F2 control: restore `ssa.cpp`, same disabled assert | Passed | 0 |

I did **not** rerun the full 9-configuration `reports/m10b/run_checks.sh` gate or all 46 mutants; I audited every gate row and log, and independently rebuilt and ran the debug SSA suite plus the targeted duplicate-scan mutant probe.

## Gate / scope status

- `reports/m10b/checks.tsv`: **102/102 PASS**, every row has a matching `reports/m10b/logs/<name>.log`.
- `reports/m10b/logs/` contains 104 `.log` files; the two unreferenced extras are `build_round11.log` and `build_round12.log`. Both are untracked, ignored by `.git/info/exclude`, absent from the frozen diff, and do not affect any gate row. Housekeeping observation only.
- 9 configurations × 21 ctest tests; 48/48 byte equality; 46/46 mutants killed; O1 9 stages, O2 24 stages.
- No `spec/` or `SCOPE.md` edits, no change to `578c1ae`, no M11 implementation, no weakened gate rows.
- No code defect was found in the SSA memory substrate, transformations or verifier behavior; the build and SSA unit tests pass from the current tree.

**Verdict rationale:** the implementation and gate evidence are green, but the round-12 F1 documentation fix is incomplete: the §2 table still contains a duplicated rule and three diagnostics that do not exist, and a related stale V8 reference remains in the research record. That is an actionable in-scope defect, so this round is `NEEDS_CHANGES`, not `PASS`.
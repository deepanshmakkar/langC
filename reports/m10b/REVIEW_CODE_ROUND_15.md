I'll start by orienting myself in the repo and verifying the frozen diff hash.Hash matches. Now let me check the gate's diff-matches-tree row and exclusion list.## Round 15 review — M10b

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 2
FINDINGS: M10b-R15-F1 reports/m10b/M10B_IMPLEMENTATION.md:75,:138
          M10b-R15-F2 reports/m10b/CODE_REVIEW_REQUEST.md:27
EVIDENCE: reports/m10b/{M10B.diff,M10B.diff.sha256,checks.tsv,test_counts.tsv,mutation-labels.txt,
          mutations.log,byte_equality.tsv,opt_vs_baseline_578c1ae.tsv,baseline_578c1ae.tsv,
          pipeline-O1.txt,pipeline-O2.txt,run_checks.sh,logs/}; src/ssa/{opt.cpp,ssa.cpp,typed.cpp};
          src/llvm/llvm_ir.cpp; tests/unit/{ssa_opt_test.cpp,llvm_memory_test.cpp}
```

### Findings

| ID | Sev | file:line | Spec / contract reference | Evidence | Correction | Acceptance check |
|---|---|---|---|---|---|---|
| M10b-R15-F1 | MINOR | `reports/m10b/M10B_IMPLEMENTATION.md:75` and `:138` | `reports/m10b/PROPOSAL.md:150-158` §5.1 (`m10b.alias.1` table, row "same slot, disjoint byte ranges → NoAlias"); `03_IR_AND_OPTIMIZATION_SPEC.md` §9.1; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80` (M10 gate: correctness argument + explicit limitations) | §4 alias row says "`MustAlias` for identical slot/offset/width accesses, `NoAlias` for distinct slots, `MayAlias` otherwise"; §7 says "distinct slots do not alias, everything else may alias". Code returns `NoAlias` for same-slot disjoint ranges (`src/ssa/opt.cpp:2323-2327`, `if (!overlap) return Alias::NoAlias;`), and `tests/unit/ssa_opt_test.cpp:2810-2818` asserts exactly that ("Two accesses of one slot that do not overlap are NoAlias"). `PROPOSAL.md:154` requires it. So two record sentences contradict the frozen contract, the code and the test. (Conservative-direction error: no behaviour impact.) | Restate the record's alias row as the five PROPOSAL §5.1 rows (distinct slots → NoAlias; same slot, disjoint → NoAlias; same slot, overlapping → MayAlias; same slot, identical range+width → MustAlias; unproven → MayAlias) and make §7 say the same. Optionally add the disjoint row to `reports/m10b/TRACEABILITY.md:28-30`, which scopes its sentence to "other same-slot overlaps" and therefore only omits it. | `grep -n "MayAlias otherwise\|everything else may alias" reports/m10b/*.md` returns nothing; §4's alias row, `PROPOSAL.md:150-158` and `src/ssa/opt.cpp:2316-2332` agree row-for-row; `tests/unit/ssa_opt_test.cpp:2804-2821` still passes. |
| M10b-R15-F2 | MINOR | `reports/m10b/CODE_REVIEW_REQUEST.md:27` | `reports/m10b/FIXES_CODE_ROUND_14.md:23` ("every backticked `test*` name in the four reports was checked to resolve to a definition in `tests/unit/`)"; `AGENTS.md` milestone loop step 3 (evidence must be independently checkable) | The round-14 history sentence "stale `testStoreIsObservableRoot` citations" still carries a backticked `test*` name that does not resolve — the test is `testStoreIsDceRoot` (`tests/unit/ssa_opt_test.cpp:2957`). Script over the five docs: 36 backticked `test*` tokens, exactly one unresolved test name (this one; the only other hit is the English word `tests` in `M10B_IMPLEMENTATION.md:83`). `grep -rn testStoreIsObservableRoot tests/` is empty. The three round-14 citations themselves (`RESEARCH_RECORD.md:50,:156`, `CODE_REVIEW_REQUEST.md:55` region) are correctly renamed. | Name the live test, or drop the backticks so the sentence reads as prose about the removed name (e.g. "stale references to the removed test name"). | Re-run the resolution script: zero backticked `test*` tokens without a `void test…` definition in `tests/unit/*.cpp`; then `FIXES_CODE_ROUND_14.md:23`'s universal claim is true. |

### Checks run (all read-only; builds only in a scratch tree under `/dev/shm`)

| # | Check | Result |
|---|---|---|
| 1 | Frozen diff: `sha256sum -c reports/m10b/M10B.diff.sha256` → `d332e907…4239` | rc 0 |
| 2 | `git diff HEAD` under the gate's 10 exclusions `cmp`-ed with `reports/m10b/M10B.diff` (`run_checks.sh:169`) | rc 0, identical |
| 3 | `checks.tsv`: 102 rows, 102 PASS, 102 log files, no missing/extra/empty log, names unique | rc 0 |
| 4 | `test_counts.tsv`: 9 configurations × 21 tests, each "100% tests passed, 0 failed out of 21" | rc 0 |
| 5 | Mutants: 46 labels in `mutation-labels.txt` == 46 `MUTANT … killed` in `mutations.log`, 0 SURVIVED/BUILD-FAILED/"no diagnostic captured"; harness 6 `disable_pass` + 17 `disable_check` + 23 `run_mutant` = 46 | rc 0 |
| 6 | `byte_equality.tsv`: 48 rows, 48 `equal=yes`, 64-hex hashes | rc 0 |
| 7 | Pipelines: `pipeline-O1.txt` 9 stages / `pipeline-O2.txt` 24 stages == `src/ssa/opt.cpp:2824-2864`; 21 contract entries, 32 test refs all defined and registered | rc 0 |
| 8 | Round-14 F2 sentence recomputed from both TSVs: 15 baseline rows, baseline exe +96/+104 B with identical IR, four O0 workloads 16232→15904, exe O1==O2 on all 16, IR growths only `double_neg` 549→599 and `dup_expr` 741→827 — every asserted number matches `RESEARCH_RECORD.md:173-178` | rc 0 |
| 9 | Round-14 F3: `grep -rn observable src/ include/` → only `src/ssa/opt.cpp:140` (DCE-root contract, cites 03:311-315, allowed), `:505`/`:995` are trap/ADCE comments; `opt.cpp:2671-2672` states the documented no-observer/DCE reason | rc 0 |
| 10 | Backticked-`test*` resolution over the five docs | rc 0, 2 unresolved (F1-word `tests`, F2) |
| 11 | `git rev-parse HEAD` = `578c1ae`; name-only diff has no `spec/`, no `SCOPE.md`; "M11" only in scope/limitation sentences; no stray files | rc 0 |
| 12 | Independent scratch build (`CXX=clang++ cmake --preset debug`; ninja) + `langc_ssa_opt_tests`, `langc_ssa_tests`, `langc_llvm_memory_tests` | rc 0 / 0 / 0 / 0 |
| 13 | Mutants re-applied by hand in scratch: DSE barrier deleted → rc 134 at `tests/unit/ssa_opt_test.cpp:2931`; `no-field-exact` → rc 134 "got instead: SSA load result type mismatch"; `no-dse` → rc 134 at `tests/unit/ssa_opt_test.cpp:2877`; restore → build+suite rc 0 | rc 134/134/134/0, matches `mutations.log` |
| 14 | `bash reports/m10b/run_checks.sh` (nine configurations) | **not run** — watchdog; rows, logs and artifacts audited instead; components and three mutants rerun independently |

### Examined and dismissed as false positives

- `CODE_REVIEW_REQUEST.md:12` "four memory-writer barriers" vs `RESEARCH_RECORD.md:187` "five … barriers": correct — `PROPOSAL.md:248` names four *passes*; `load-licm` has a call sentinel and a store arm, giving five mutants.
- `RESEARCH_RECORD.md:196` "mutants 44/44 killed" is inside the "rounds 1-2, … round 10" section and matches `FIXES_CODE_ROUND_10.md:15` ("39 → 44 mutants"); history, not a current claim.
- `M10B_IMPLEMENTATION.md:105` mutant breakdown names 9 of the 23 `run_mutant` rewrites without an "including"; the stated totals (46/6/17) and every named label are exact, and the five barrier mutants are named in the preceding bullet, so it reads as a partial list, not a false count.
- `CODE_REVIEW_REQUEST.md:57-58` "six V2/V9 acceptance fixtures" traces to `FIXES_CODE_ROUND_7.md:13` (the six fixtures added to `testVerifierMemoryRules`); observable/pointer semantics, zero-init, effects and closure rules otherwise agree with `src/ssa/ssa.cpp:280-660` and `src/llvm/llvm_ir.cpp`.

Round-14 F2 and F3 are genuinely fixed; F1 is fixed at the three cited lines only, with one backticked remnant. No code defect found this round: the memory model, V1–V11, the six transformations, the typed/LLVM projection and the DCE store root match the diff and the spec, and the mutant log is reproducible.

Skipped: the full 9-config `run_checks.sh` rerun and a fresh 48-program byte-equality rebuild (watchdog budget) — residual risk is limited to a config-specific failure not visible in the audited per-row logs or my clang/debug rebuild; `/tmp` is read-only here, so all scratch work ran under `/dev/shm`.
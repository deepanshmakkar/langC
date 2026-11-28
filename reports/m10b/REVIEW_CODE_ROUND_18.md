## Review result — M10b, round 18

```text
MILESTONE: M10b
VERDICT: PASS
CRITICAL: 0  MAJOR: 0  MINOR: 0
FINDINGS: NONE
EVIDENCE: reports/m10b/checks.tsv (102/102 PASS), reports/m10b/logs/ (102 row logs),
  reports/m10b/test_counts.tsv, reports/m10b/mutations.sh, reports/m10b/mutations.log,
  reports/m10b/mutation-labels.txt, reports/m10b/byte_equality.tsv,
  reports/m10b/pipeline-O1.txt, reports/m10b/pipeline-O2.txt, reports/m10b/M10B.diff,
  reports/m10b/M10B.diff.sha256, reports/m10b/M10B_IMPLEMENTATION.md:105,
  reports/m10b/CODE_REVIEW_REQUEST.md:32-38, reports/m10b/FIXES_CODE_ROUND_17.md
```

**The reviewed change is correct.** `reports/m10b/M10B_IMPLEMENTATION.md:105` now reads "47 mutants … six `disable_pass` entries … seventeen `disable_check` rule mutants … twenty-four `run_mutant` rewrites (… inline slot refusal …)". Scripted against the artifacts: the script has exactly 6 + 17 + 24 = 47 directives, `run_mutant no-inline-slot-refusal "$OPT"` is the first directive of the `run_mutant` block (not a separate category), the logged label sets equal the script labels both ways (47, no duplicates, `cmp` rc 0), and the log has 47 lines, all `killed rc=134`, 47 distinct failure reasons, 0 `no diagnostic captured`, 0 survivors/build failures. The two current-state count claims (`M10B_IMPLEMENTATION.md:105`, `CODE_REVIEW_REQUEST.md:33,:37,:80`) all say 47 / 6+17+24. The only smaller numbers (25/27/16/27/31/39/44/45/46) sit in round-scoped history (`FIXES_CODE_ROUND_1..16.md`), consistent with the then-current state, and `FIXES_CODE_ROUND_17.md` records the correction.

**Frozen diff**: `sha256sum reports/m10b/M10B.diff` = `74ca1e3e2300650b54222470583a193479c5f88d3d71613170f021f04a605797`, identical to `M10B.diff.sha256`; last attempt's `cmp` of `git diff HEAD` (gate exclusion list of `run_checks.sh:169`) against the frozen file returned rc 0, as did `git diff HEAD --check`; HEAD = `578c1ae` with 0 commits after it, no `spec/` or `SCOPE.md` change, 67 paths all in src/include/tests/reports/research/CMakeLists/AGENTS, no binary hunks, only untracked entry `.opencode/`. No M11 work; M11 appears only as deferred/out-of-scope text.

**Whole-gate audit**: 102 rows, 102 PASS, 102 unique names, exactly 102 logs matching row names one-for-one (plus `ctest-debug-no-tmpdir` among the ten ctest logs); expected codes 100× 0/0 and 2× 2/2; 9 configurations × 21 tests each in `test_counts.tsv` and in every `logs/ctest-*.log`; pipelines 9 (O1) and 24 (O2) stages. Row-level diff vs the accepted M10a gate shows only split/replacement rows (`opt-dump-contract` → `-o1`/`-o2`, `opt-mutations` → `m10b-mutations` + `mutation-count`) and additions; no row was weakened.

**Code**: re-read the memory substrate, V1–V11, the six transformations, typed/LLVM projection and DCE — no defect. Two observations, deliberately *not* findings: (a) the `run_mutant` parenthetical at `M10B_IMPLEMENTATION.md:105` names 12 of the 24 as illustrative examples while the stated count 24 is verified, so no arithmetic or double-count error remains; (b) `"SSA call to unknown function"` exists twice (`src/ssa/ssa.cpp:331` in `effectsFor`, `src/ssa/ssa.cpp:775` in the `verify` call pass); V1's effect-equality check (`src/ssa/ssa.cpp:556`) calls `effectsFor` first, so the second is defensive and the mutant's replace-first edit does hit the load-bearing site (killed at `tests/unit/ssa_opt_test.cpp:2459`).

**Checks run (this run, exit codes)**

| Check | rc |
|---|---|
| `sha256sum` M10B.diff vs M10B.diff.sha256 | 0 |
| frozen diff vs `git diff HEAD` under gate exclusions (`cmp`) | 0 |
| `git diff HEAD --check`; HEAD/spec/SCOPE guards | 0; 1 (= none changed) |
| script categories `disable_pass`/`disable_check`/`run_mutant` = 6/17/24 = 47 | 0 |
| script labels vs log labels vs `mutation-labels.txt` (`cmp`/`comm`) | 0 |
| log: 47 lines, 47 killed rc=134, 47 distinct, 0 `no diagnostic captured` | 0 |
| 17 `disable_check` messages resolve literally in `src/ssa/ssa.cpp` | 0 |
| mutation anchors present in frozen sources (46 unique; 1 intentional two-site) | 0 |
| `checks.tsv` 102 rows / 102 PASS / 102 logs, names one-to-one | 0 |
| `test_counts.tsv` 9×21; every ctest log "out of 21" | 0 |
| `pipeline-O1.txt` 9, `pipeline-O2.txt` 24 | 0 |
| gcc debug build, ctest 21/21, 4 unit binaries; stage dumps diff-equal | 0 |
| gcc asan/ubsan + clang debug/asan-ubsan builds, ctest 21/21 each | 0 |
| byte equality 48/48; regenerated TSV SHA-256 identical | 0 |
| opt-contracts, registration, differential O0/O1/O2, determinism, clang-accepts-IR, memory differential, format-check, CLI rows | 0 |

Not rebuilt this round: the full 47-mutant replay and the gcc-release / clang-release / clang-asan / clang-ubsan ctest rows. The watchdog killed the earlier replay after two mutants, so those rows rest on the frozen logs (`reports/m10b/logs/`, `mutations.log`) plus the audits above; nothing in the reviewed diff touches code or those logs.

Skipped: a fresh end-to-end `run_checks.sh`; validated its rows against the recorded logs instead. Risk: the four unrerun ctest configurations and the mutation replay are accepted on frozen evidence, not on a live rebuild.
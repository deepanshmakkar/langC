# M10b code review round 16 — fixes

Reviewer run `del_mwzy1rbh_1sn0`, fresh context, `opencode-go/deepseek-v4.1-flash`, thinking `max`:

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 2
FINDINGS: M10b-R16-F1 (reports/m10b/PROPOSAL.md:242,247,280,295,328)
          M10b-R16-F2 (reports/m10b/RESEARCH_RECORD.md:83-85; src/ssa/opt.cpp:76-78)
```

Round-15 F1 and F2 themselves passed: the reviewer checked all five alias rows against the
`aliasOf` branches and the test, and scripted 35 backticked `test*` tokens (20 distinct names, all
resolving). It also re-verified the frozen diff hash `c87196fe…` against the tree, HEAD `578c1ae`,
no `spec/`/`SCOPE.md` edits, 102/102 gate rows with one log each, 9 × 21 ctest, 46/46 mutants,
48/48 byte equality, O1 9 / O2 24 stages, 93 common gate rows unchanged versus M10 and the two
`opt-dump-contract` rows split; it reproduced a fresh clang Release scratch build (ctest 21/21) and
the memory differential fixture at O0/O1/O2 (stdout `9` each), and found no code defect.

| # | Severity | Finding | Fix |
| --- | --- | --- | --- |
| F1 | MINOR | The approved proposal names an `alias default` mutant (§6, §7.3, §9.3) that the harness never had; only `alias-must-may` pinned the alias fold, so the `MayAlias` default branch was untested by mutation | Added `run_mutant alias-default` (flips the trailing `return Alias::MayAlias;` to `NoAlias`), label appended and list re-sorted → 47 mutants; the mutant is killed at `tests/unit/ssa_opt_test.cpp:2808` by the `testAliasModel` assertion on the unproven pair (`aliasOf(first, second) == MayAlias`, rc 134). Counts updated to 47 (6 `disable_pass` + 17 `disable_check` + 24 `run_mutant` = 47) in `M10B_IMPLEMENTATION.md:105` and `CODE_REVIEW_REQUEST.md:32,:74`; round 17 found the line-105 enumeration double-counted the inline slot-refusal rewrite, corrected in `FIXES_CODE_ROUND_17.md` |
| F2 | MINOR | The alias decision rule in `RESEARCH_RECORD.md` and the `m10b.alias.1` contract string both omitted the disjoint-range case that the code and tests implement | Both now enumerate all cases: distinct slots and disjoint ranges → `NoAlias`, overlapping ranges → `MayAlias`, identical range+width → `MustAlias`, non-memory operands and the default → `MayAlias` |

## Evidence after the fixes

- `bash reports/m10b/mutations.sh` rc 0: 47 labels, 47 killed, 0 `SURVIVED`, 0
  `no diagnostic captured`; harness labels == `reports/m10b/mutation-labels.txt` (sorted).
- `reports/m10b/M10B.diff` regenerated; hash in `reports/m10b/M10B.diff.sha256`.
- Full gate `bash reports/m10b/run_checks.sh` rc 0, 102/102 PASS (`reports/m10b/checks.tsv`).

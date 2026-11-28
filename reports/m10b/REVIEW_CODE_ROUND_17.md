I'll start by verifying the frozen diff and reading the required reports.MILESTONE: M10b  
VERDICT: **NEEDS_CHANGES**  
CRITICAL: 0  MAJOR: 0  MINOR: 1  
FINDINGS: M10b-R17-F1 — reports/m10b/M10B_IMPLEMENTATION.md:105 (secondary: reports/m10b/FIXES_CODE_ROUND_16.md:23)  
EVIDENCE: reports/m10b/M10B.diff (+.sha256), checks.tsv, logs/, mutations.log, mutation-labels.txt, byte_equality.tsv, test_counts.tsv; independent scratch runs under `/dev/shm/rv17`

Round-16 F1 and F2 are genuinely fixed, the frozen diff matches the tree, and I found no code defect. One documentation-accounting defect remains, in the mutant breakdown.

## Findings

| ID | Sev | Location | Spec/authority | Evidence | Correction | Acceptance check |
|---|---|---|---|---|---|---|
| M10b-R17-F1 | MINOR | `reports/m10b/M10B_IMPLEMENTATION.md:105`; also `reports/m10b/FIXES_CODE_ROUND_16.md:23` | M10b gate row `mutation-count` (`reports/m10b/run_checks.sh:86`) and AGENTS.md Required Milestone Loop: mutation evidence must be accurately accounted | Line 105: "47 mutants … six `disable_pass` entries (slot-promote, store-forward, load-cse, dse, sroa, load-licm), the inline slot-refusal mutant, seventeen `disable_check` rule mutants … and twenty-four `run_mutant` rewrites". `no-inline-slot-refusal` is itself one of the 24 `run_mutant` directives (`reports/m10b/mutations.sh:91`; `reports/m10b/mutation-labels.txt:28`), so the enumeration is 6+1+17+24 = **48**, not 47. The totals 47/6/17/24 are each correct; only the separate inline clause double-counts. `FIXES_CODE_ROUND_16.md:23` claims line 105 states "47 (6 `disable_pass` + 17 `disable_check` + 24 `run_mutant`)", which line 105 does not say | Remove the standalone inline clause and make it an example of the 24 `run_mutant` entries (e.g. "…twenty-four `run_mutant` rewrites, including the inline slot-refusal refusal…"), then make the FIXES16 description match the actual text | Line 105's categories sum to 47; `grep -c '^disable_pass'` = 6, `grep -c '^disable_check'` = 17, `grep -c '^run_mutant'` = 24; `no-inline-slot-refusal` is not presented as a fourth category; FIXES16:23 quotes line 105 accurately |

## Verified fixes and gates

- **F1 (alias-default):** label exists in `mutations.sh`, `mutation-labels.txt` and `mutations.log`; anchor text occurs exactly once and inside `aliasOf` (`src/ssa/opt.cpp:2317`); it flips the real trailing `return Alias::MayAlias;` to `NoAlias`. Manually applying the same mutation in a scratch tree kills `testAliasModel` at `tests/unit/ssa_opt_test.cpp:2808` on the partial-overlap pair (`assertion … == opt::Alias::MayAlias`, rc 134), i.e. the right reason, not a build failure. Script/log/list labels are 47/47/47, equal as sets.
- **F2 (alias rule):** `reports/m10b/RESEARCH_RECORD.md:83-85` and the `m10b.alias.1` contract string (`src/ssa/opt.cpp:76-78`) now enumerate distinct slots and disjoint ranges → NoAlias, overlapping ranges → MayAlias, identical range+width → MustAlias, non-memory and default → MayAlias. That matches `aliasOf` and PROPOSAL §5.1 (`PROPOSAL.md:149-158`).
- **Accounting elsewhere:** `CODE_REVIEW_REQUEST.md:32-35,72-80`, `RESEARCH_RECORD.md:172`, `TRACEABILITY.md:23` all use 47 (or the historical round-10 44/44), 102 checks, 9×21 tests, 48/48 byte equality; the proposal's historical `alias default` sentences remain true.
- **Repository state:** HEAD `578c1ae2e359ecea3e21d21ee2c994c72f43ad3c`; frozen SHA-256 `ac63064c6b6d982c46d944e5234df56600d543e57de77ffecf1cb4aa4df27153` matches its record; `git diff HEAD` under the gate exclusion list is byte-identical to `reports/m10b/M10B.diff`; 66 tracked files changed, 60 in the freeze (6 tracked evidence files excluded); no `spec/` or `SCOPE.md` edits; no M11 files, no untracked `.cpp/.h`, no stray build artifacts in the diff.
- **Gate table:** 102/102 rows PASS; exactly 102 logs, one per row, names match; `test_counts.tsv` 9 configurations × 21 tests; O1 pipeline 9 stages, O2 24 stages; `opt-contracts` has 21 entries all resolving to tests (test asserts size 21 at `tests/unit/ssa_opt_test.cpp:292`).
- **Code review:** no defect found in the verifier (address-class closure, alloca/slot binding, exact-field/whole-scalar rules, diagnostics), `aliasOf`, store-forward/load-CSE/DSE (single-block scans; DSE's no-load-barrier is sound only under the declared store-forward precondition, and V5/V6/V11 exclude partial overlaps), SROA, slot promotion (dominance plus single-store; the self-store case is impossible on valid SSA), load LICM (calls/same-address stores block; preheader dominates; loads do not trap; zero-init defines unwritten slots), DCE/GVN/inline, typed projection and LLVM emission.

## Checks I ran (all read-only in the repo; builds in `/dev/shm/rv17`)

| # | Command / check | Result | Exit |
|---|---|---|---|
| 1 | `sha256sum reports/m10b/M10B.diff` vs `M10B.diff.sha256` | `ac63064c…27153` matches | 0 |
| 2 | `git diff HEAD -- . <gate exclusions> \| cmp - reports/m10b/M10B.diff` | identical; 60 diff paths | 0 |
| 3 | `git rev-parse HEAD`; `git diff HEAD -- spec SCOPE.md \| wc -c` | `578c1ae…`; 0 bytes | 0 |
| 4 | Python accounting of `checks.tsv` + `logs/` | 102 rows, all `PASS`; 102 logs, names match | 0 |
| 5 | Regex accounting of `mutations.sh` / `mutations.log` / `mutation-labels.txt` | 47/47/47, set-equal, sorted unique; 0 survived/build-failed | 0 |
| 6 | Scratch full GCC Debug build + `ctest --preset debug -j4` | build ok; 21/21 passed | 0 |
| 7 | Scratch Clang ASan configure/build + `ctest --preset asan -j4` | build ok; 21/21 passed | 0 |
| 8 | Manual `alias-default` flip in scratch + `langc_ssa_opt_tests` | assertion at `ssa_opt_test.cpp:2808`, killed | 134 |
| 9 | `--dump-passes` O1/O2 vs `pipeline-O1.txt` / `pipeline-O2.txt` | diffs empty; 9 / 24 stages | 0 |
| 10 | Memory differential O0/O1/O2; `clang -x ir -c`; zeroinit count | stdout `9` each; IR accepted; 5 `zeroinitializer` | 0 |
| 11 | Byte equality: current release + baseline `git archive 578c1ae` release, then `byte_equality.sh` | 48 rows, all `equal=yes` at O0/O1/O2 | 0 |
| 12 | `git diff HEAD --check`; untracked `*.cpp/*.h/*.hpp` | clean; 0 | 0 |
| 13 | Contract table / test-name resolution | 21 entries; gate row `opt-contracts` PASS; ctest green | 0 |

Note: an early scratch `ctest` returned 13/21 failed solely because only four build targets had been compiled (missing test executables); after the full build it was 21/21. Not a defect and not counted as evidence.

I could not find any code, gate, byte-equality, stage, scope or evidence discrepancy other than F1; with that one MINOR corrected, this should pass.

Skipped: the full 102-row `run_checks.sh` and the other seven ctest configurations; I relied on the recorded rows/logs and independently reran Debug, ASan, the dumps, the memory differential and byte equality. Risk: a non-Debug/ASan configuration-specific failure or a non-`alias-default` mutant dying for a non-assertion reason remains unverified by me, though the mutation log shows assertion text for all 47.
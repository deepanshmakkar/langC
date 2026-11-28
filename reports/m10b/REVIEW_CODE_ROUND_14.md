I'll start by orienting in the repo and verifying the frozen diff hash.Review complete. Nothing in the repository was modified.

## Verification of the round‑13 fixes

| Round‑13 finding | Status |
|---|---|
| m1 — §2 cited diagnostics that do not exist; V8 rule reference stale | **Fixed.** `reports/m10b/M10B_IMPLEMENTATION.md` §2 (lines 29–58) now cites only real messages: V3 names all three `require_defined` messages (`SSA use of undefined value` @`src/ssa/ssa.cpp:834`, `SSA value used outside its dominator` @:839, `SSA use before definition in block` @:842, emitted from the lambda at `src/ssa/ssa.cpp:832-845`); V6 cites only `SSA scalar access must cover the whole slot` (`src/ssa/ssa.cpp:625-628`); V11 cites `SSA aggregate access is not an exact field` (`src/ssa/ssa.cpp:630-642`); V10 cites `SSA aggregate layout is not canonical` / `SSA slot aggregate layout mismatch` (`src/ssa/ssa.cpp:499-518`, `:543-549`). V6 keeps the proposal's aggregate offset/width clause exactly as `reports/m10b/PROPOSAL.md:113` writes it, but no longer repeats V11's exclusivity rule → "width/offset only" holds. |
| m2 — stale V8 reference in the DSE section | **Fixed.** `reports/m10b/RESEARCH_RECORD.md:115-130` now cites V5/V6/V11 and the O2 order (`store-forward`, then `load-cse` which only removes loads, then `dse`), consistent with `src/ssa/opt.cpp:99-109` (contract precondition + description), `src/ssa/opt.cpp:2515-2517` (code comment) and `reports/m10b/pipeline-O2.txt`. `grep` for "V8 admits", "25 stages", "alias stage" in the reports: rc=1, no hits. |

Automated check over §2: 21 backticked `SSA …` spans, **20 exist literally** in `src/ssa/ssa.cpp`; the single non-match is the intentionally templated `SSA instruction effect declaration mismatch in <fn>, <kind>: declared … expected …` (`src/ssa/ssa.cpp:552-566`), which is excepted. Rule attachment was verified by reading the verifier body for V1–V11, not by trusting §2.

## Checks I ran

| Check | Result |
|---|---|
| `sha256sum reports/m10b/M10B.diff` | `46d825e2…1400a370`, equals `reports/m10b/M10B.diff.sha256` |
| `git diff HEAD` (gate excludes) \| `cmp - reports/m10b/M10B.diff` | rc 0 |
| `git diff HEAD --stat -- spec SCOPE.md` | empty (rc 0) |
| HEAD | `578c1ae` |
| Frozen diff file accounting | 57 headers = 63 name‑status − 6 excluded evidence files; no `reports/m10b/logs/*`, no build output, no M11 files |
| `reports/m10b/checks.tsv` | 102/102 `PASS`, only `unknown-command` and `opt-invalid-level` non-zero (exp=act=2) |
| log per row (`-s reports/m10b/logs/<name>.log`) | `missing=0`, 102 logs |
| `reports/m10b/gate.out` tail | `M10 checks: 0 failure(s)` |
| `reports/m10b/test_counts.tsv` | 9 configs × `out of 21`, all pass |
| `reports/m10b/mutations.log` | 46 killed, 0 `no diagnostic captured` |
| `reports/m10b/byte_equality.tsv` | 48 rows, 48 `equal=yes` |
| `pipeline-O1.txt` / `pipeline-O2.txt` | 9 / 24 lines, match `optimize()` in `src/ssa/opt.cpp` |
| M10a→M10b row diff | 93 shared rows, 11 differ, all path renames / tidy wrapper / extra excludes; `opt-dump-contract`+`opt-mutations` replaced by stricter ordered‑diff and count rows → gate not weakened |
| Scratch build in `/dev/shm/m10b14` (`cmake --preset debug`, `--build`) | rc 0, rc 0 |
| `ctest --preset debug` (scratch) | rc 0, `100% tests passed, 0 tests failed out of 21` (53.88 s) |
| `langc_ssa_opt_tests`, `langc_ssa_tests` (scratch) | rc 0, rc 0 |
| Mutant spot check `dse-call-barrier` | build rc 0, suite rc 134 — `tests/unit/ssa_opt_test.cpp:2931` `Assertion 'countKind(program, SsaInst::Kind::Store) == 2' failed` |
| Mutant spot check `no-field-exact` (V11) | build rc 0, suite rc 134 — `tests/unit/ssa_opt_test.cpp:2329` `Assertion 'rejected' failed` |
| §2 diagnostics script vs `src/ssa/ssa.cpp` | 20/21 literal, 1 excepted template |
| Backticked `test*` names over the four reports vs 275 definitions | 3 stale citations (F1) |

## Findings

| ID | Sev | Location | Finding | Correction | Acceptance |
|---|---|---|---|---|---|
| F1 | MINOR | `reports/m10b/RESEARCH_RECORD.md:50`, `reports/m10b/RESEARCH_RECORD.md:156`, `reports/m10b/CODE_REVIEW_REQUEST.md:55` | These cite `testStoreIsObservableRoot`, which does not exist. The round‑6 fix (`reports/m10b/FIXES_CODE_ROUND_6.md:13`) renamed it to `testStoreIsDceRoot` (`tests/unit/ssa_opt_test.cpp:2934`, registered `tests/unit/ssa_opt_test.cpp:3219`). A script over M10B_IMPLEMENTATION.md / RESEARCH_RECORD.md / TRACEABILITY.md / CODE_REVIEW_REQUEST.md finds no other stale test name. This is the residual of the round‑6 rename, not a new claim. | Replace the three names with `testStoreIsDceRoot`. | Every backticked `test*` name in the four reports resolves to a definition in `tests/unit/*.cpp`. |
| F2 | MINOR | `reports/m10b/RESEARCH_RECORD.md:174` | "Executable sizes are unchanged for all 16 workloads" is not supported by the report's own artifacts. `reports/m10b/baseline_578c1ae.tsv` has only 15 rows (`inline_phi` absent), and executable bytes differ from baseline by −96 B (−104 B for `factorial`) on 12/15 rows at O0 and 8/15 at O1, with byte‑identical IR. Within our build, O0 differs from O1/O2 on `neg_expr`, `neg_literal`, `neg_local`, `fold_chain` (16232 → 15904), which `reports/m10b/M10B_IMPLEMENTATION.md` §6 says explicitly, while O1 == O2 on all 16. The `reports/m10b/FIXES_CODE_ROUND_1.md` record says this was corrected, so the sentence is a leftover. | Say what is actually measured: O1 and O2 executables are equal in every row; the baseline exe column is not comparable (drift, identical IR); O0 differs on four workloads. | Sentence matches the two tsv files and §6. |
| F3 | MINOR | `src/ssa/opt.cpp:2671-2672` | The added comment "A slot that is only stored to is still an observable write; promoting it away would erase the write itself" restates the premise the round‑6 fix removed from the reports: `reports/m10b/RESEARCH_RECORD.md:151-152` says "under the no-escape substrate such a write has no observer, but removal belongs to DCE, not promotion". `slotsPromotable` declines a store‑only slot for policy reasons, not because the write is observable. (`src/ssa/opt.cpp:140`, "is a root because it is an observable write (03:311-315)", is spec wording for the DCE root set and is fine.) | Reword to the documented reason: the write has no observer, but eliminating slot writes belongs to DCE, so promotion declines it. | No document or comment claims a store‑only slot's write is observable; `grep -n "observable write" src/ssa/opt.cpp` shows only the DCE spec citation or nothing. |

Not findings, for the owner's awareness: `reports/m10b/RESEARCH_RECORD.md:193` "mutants 44/44 killed" is a dated round‑10 record (46 today) and reads as historical; the `opt-contracts` gate row only greps contract IDs in the implementation doc, so it names contracts without checking `src/ssa/opt.cpp` (new row, not a weakening).

## Verdict

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 3
FINDINGS: F1 reports/m10b/RESEARCH_RECORD.md:50, :156 + reports/m10b/CODE_REVIEW_REQUEST.md:55
          F2 reports/m10b/RESEARCH_RECORD.md:174
          F3 src/ssa/opt.cpp:2671-2672
EVIDENCE: reports/m10b/checks.tsv, reports/m10b/gate.out, reports/m10b/test_counts.tsv,
          reports/m10b/mutations.log, reports/m10b/byte_equality.tsv,
          reports/m10b/pipeline-O{1,2}.txt, reports/m10b/M10B.diff(.sha256),
          reports/m10b/logs/*.log
```

Substance is clean: hash and tree match, 102 gate rows PASS with one log each, 9 configs × 21 tests, 46/46 mutants killed (two re‑killed independently in a scratch build), 48/48 byte equality, O1 9 / O2 24 stages, no gate weakening, no spec/scope edits, no stray files in the frozen diff. All three findings are documentation/comment accuracy, one‑line fixes; the two round‑13 findings are genuinely closed.

Checks I did not re‑execute: the full `run_checks.sh` (built the debug config and its suites, plus two mutants, instead) and the baseline worktree rebuild for `byte_equality` (verified the 48/48 artifact and the script rather than reproducing it). Risk: F2's baseline exe column drifts in this environment, so the exe numbers should stay out of any regression claim.
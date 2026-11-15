## M6 round-10 review

```text
MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 3
FINDINGS: M6-R10-1 tests/unit/borrow_test.cpp:1868-1914; M6-R10-2 src/analysis/borrow.cpp:281,287; M6-R10-3 reports/m6/FIXES_ROUND_9.md:3,19
EVIDENCE: reports/m6/{M6.diff,diff.sha256,checks.tsv,test_counts.tsv,logs/*,REVIEW_ROUND_9.md,FIXES_ROUND_9.md}; independent probes in /dev/shm (not persisted)
```

**No behavioral defect found in the M6 deliverable.** R9-1, R9-2, R9-3 all confirmed; the three findings are a test-coverage gap, dead code, and report provenance.

### R9 close-out (independently probed, not trusted)

- **R9-1 FIXED — confirmed.** `checkReferenceWrite` (src/analysis/borrow.cpp:787-800) is called for all four dest forms: Borrow src/analysis/borrow.cpp:986, Copy :1009, Move :1025, Call :1053. My probes (distinct from the suite's): `y = r` → 1×E0404, `y = move r` → 1, `y = &w` → 1, `y = call()` → 1, **shared** loan `q = &y` + `y = r` → 1 "write to a borrowed reference carrier" (Q4). NLL control, write after `q`'s last use → 0 (P6/Q5). Parameter forwarding `consume(p)` → 0 (P7). Reassigning a *local* carrier (`q=&mut y; q=&mut w`) → 0, i.e. no over-firing on the carrier/pointee disjointness case.
- **R9-2 — confirmed, conservative only.** Repro `y=&x; r=&mut y; r=&mut v; StorageDead(x); c=*r; out=*c` still yields E0405 at the deref (span 13); documented verbatim at reports/m6/M6_IMPLEMENTATION.md:75-76 ("dead-carrier over-approximation; no unsafe acceptance"). I found no path where the dead carrier hides a dangling read.
- **R9-3 — confirmed accurate.** reports/m6/M6_IMPLEMENTATION.md:74-75 now states the carrier-write rule; the R9-2 limitation is disclosed; the old overstatement is gone. (Provenance caveat below.)

### Findings

**M6-R10-1 — MINOR — R9-1 acceptance tests incomplete.**
tests/unit/borrow_test.cpp:1868-1914. `testCarrierWriteConflict` hardcodes a *mutable* loan (`borrowInst(q, localPlace(y), true)`) and only the four kinds at :1904-1914 were added. Round 9 required a shared-loan variant (§5.4) and an NLL-after-last-use control; neither exists (grep: only these four wrappers; :312 tests a referent write, not a carrier write). Behavior is correct — my probes give exactly 1 E0404 (shared loan) and 0 (NLL control) — but the regression net for the just-fixed CRITICAL does not cover the shared-loan path or lock in that the check is NLL-sensitive.
*Correction:* add `testSharedLoanCarrierWriteConflict` (shared loan over `y`, write `y = r`, read `*q` ⇒ exactly 1 E0404) and `testCarrierWriteAfterLastUseAllowed` (read `*q` before `y = r` ⇒ 0).
*Acceptance:* 87 tests, all pass; gate rerun; both cases fail if `checkReferenceWrite` is reverted to `mutable_loan`-only or made unconditional.

**M6-R10-2 — MINOR — dead local `argument_loans`.**
src/analysis/borrow.cpp:281 declares and :287 pushes into `argument_loans`, which is never read; inheritance is implemented through `inherited` instead. Harmless, but it is dead state in the conflict-transfer path and survives clang-tidy only because it is written.
*Correction:* delete both lines. *Acceptance:* build + 85 tests unchanged, clang-tidy clean.

**M6-R10-3 — MINOR — fixes report records only the pre-fix hash.**
reports/m6/FIXES_ROUND_9.md:3 cites `0277dd97…` (the reviewed tree) and :19 says "full gate rerun on the frozen staged tree", but the report mtime is 08:51:54, *before* the final src/analysis/borrow.cpp edit at 09:08:55; the post-fix tree (624bc4a4…) and the gate timestamp (09:25:58) are not recorded. The gate itself is fresh (logs > code), so this is provenance, not staleness.
*Correction:* add the evaluated hash `624bc4a4…` and log timestamp to the fixes report. *Acceptance:* report names the exact tree the gate ran on.

### M6 gate verification

- **Diff identity:** `git diff --cached` excluding reports/m6/M6.diff and diff.sha256 = `624bc4a4a511b6af95a16cdd37e909060d69db9afe8f5740bcb668d2af83d6fa`, verified twice (in place and from a `cp -a` copy), byte-identical to reports/m6/M6.diff (7282 lines, 97 staged paths). Working tree matches the reviewed diff; I made no edits or stage operations.
- **62/62 checks:** reports/m6/checks.tsv has 62 rows, zero non-PASS; the 62 log files all carry the post-fix timestamp. (I did not re-run the 9-config matrix — the repo is read-only for this session and the prior full rerun was killed; I verified the logs and rebuilt the suites instead.)
- **9×16 ctest / 85 borrow tests:** test_counts.tsv shows 16/16 for all 9 configs; I rebuilt the staged tree and ran `langc_borrow_tests` (rc=0), clang-format clean.
- **M1–M5 regressions:** all seven contract scripts pass in a writable copy — version, M2 frontend, M2 golden, bridge 105/105, M3 24/24, M4 e2e 57/57, M4 differential 9/9. The one ctest failure I saw (`langc_version_contract`) is an artifact of an out-of-tree build dir: tests/version/version_contract_test.sh branches on `git rev-parse` in CWD, and passes when run from the source tree.
- **Spec coverage:** thin/fat carriers, liveness, slice coercion, place overlap, BoundsCheck MIR (verifier-gated, SSA-rejected until M8), conflicts, reborrows, outlives — all present and exercised.

**Non-blocking notes (no action requested):** `Move` with a deref source is checked only as a read (src/analysis/borrow.cpp:1017-1021), but the pipeline is safe because definite initialization rejects projected moves (src/analysis/ownership.cpp:356, E0403). Different-root places overlap when either side has a deref (src/analysis/borrow.cpp:625-628), so `o = *p` for a reference *parameter* is rejected — spec-§5.3-conformant and documented at reports/m6/M6_IMPLEMENTATION.md:14-15, but it makes reference parameters nearly unusable once the frontend can express them. Region-constraint E0405 (src/analysis/borrow.cpp:1174) remains effectively unreachable; branch-condition E0404 uses the terminator span rather than the condition.

Not checked: the 9-config build matrix was not re-executed by me (recorded-log inspection only); no OS-level isolation claim is made — only reads and out-of-tree builds were used, and no repository file was modified.
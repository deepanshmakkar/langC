MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 2
FINDINGS: M6-R12-1 (`tests/unit/borrow_test.cpp:1914-1916`); M6-R12-2 (`reports/m6/REVIEW_REQUEST.md:29`)
EVIDENCE: `reports/m6/M6.diff`, `reports/m6/diff.sha256`, `reports/m6/checks.tsv`, `reports/m6/test_counts.tsv`, `reports/m6/logs/`, `reports/m6/FIXES_ROUND_9.md`, `reports/m6/REVIEW_ROUND_11.md`

## M6-R12-1 — MINOR — Shared carrier fixture still reuses span 20..21

- File: `tests/unit/borrow_test.cpp:1914-1916`; helper defaults `tests/unit/borrow_test.cpp:154-163`; dedup `src/analysis/borrow.cpp:674-682`.
- Spec: `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md:308-311` (shared/mutable and last-use NLL tests); `AGENTS.md` Required Milestone Loop steps 2–4; R10-1b correction “give each fixture distinct spans”.
- Evidence: In `testSharedLoanCarrierWriteConflict`, the write `copyInst(y, r)` at `:1914` and the load `copyInst(out, q)` at `:1915` both use the default span `20..21`; `load.span` is never set. The four mutable fixtures (`:1899`) and the NLL fixture (`:1933`) set the load span to `40..41`; the shared fixture was missed. `diagnose()` deduplicates by `(code, span, file)`, so a second E0404 emitted at the load would be hidden. This is a residual test-robustness gap, not a current analyzer failure: the suite passes and mutation A still fails as required.
- Correction: add `load.span = span(40, 41);` after `load.source_place = derefPlace(q, false);` at `:1916`. Verified in scratch: the one-line change builds and the full borrow suite exits rc=0.
- Acceptance: write/load spans differ; suite still passes; a mutation producing a second E0404 at the load (for example, treating the shared loan as mutable) makes `testSharedLoanCarrierWriteConflict` fail instead of being deduped to count 1.

## M6-R12-2 — MINOR — Review request still says “80 borrow tests”

- File: `reports/m6/REVIEW_REQUEST.md:29`.
- Spec: `AGENTS.md` Required Milestone Loop step 2 (record counts/evidence) and the request’s own “report any claim not backed by logs”; `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-61`.
- Evidence: the request says “80 borrow tests”; `reports/m6/M6_IMPLEMENTATION.md:45` says 87 definitions (86 dispatched plus one shared helper), and the staged source/binary confirm 87 definitions and 86 `main` call sites. “80” is the pre-R10-1a count and is stale.
- Correction: change `:29` to “87 definitions / 86 dispatched (plus one shared helper)” or “86 dispatched”.
- Acceptance: the request count matches `M6_IMPLEMENTATION.md:45` and the source/objdump dispatch count.

## Verified

- Diff identity: `git diff --cached -- . ':(exclude)reports/m6/M6.diff' ':(exclude)reports/m6/diff.sha256' | sha256sum` = `3775cfc3fde86ced617d3934e0c9412ec06021d6999537ae32837dde3aad7a97`; byte-identical to `reports/m6/M6.diff`; `diff.sha256` contains the same hash. 98 diff headers; `diff.sha256` staged, `M6.diff` intentionally outside the staged diff.
- Dispatch: 87 definitions, 86 `main` calls, no duplicates; only `testCarrierWriteConflict` is helper-only. All six new tests are called once at `tests/unit/borrow_test.cpp:2073-2078`; `objdump` shows 86 call sites and all six names, with no direct helper call. Binary rc=0.
- Suite: scratch clang++ Debug build, borrow suite rc=0; `ctest --test-dir build/debug` 16/16 rc=0. Gate evidence: 62/62 checks PASS with 62 non-empty logs; 9 configurations × 16/16 in `test_counts.tsv`; `ctest-debug-no-tmpdir` 16/16.
- Mutations: A (ignore shared loans in `checkReferenceWrite`, `src/analysis/borrow.cpp:792`) makes the shared probe abort at `tests/unit/borrow_test.cpp:1919`, rc=134, while NLL passes. B (ignore liveness in `activeLoans`, `src/analysis/borrow.cpp:577,580`) makes the NLL probe abort at `tests/unit/borrow_test.cpp:1937`, rc=134, while shared passes. Clean restore rc=0.
- Provenance: `FIXES_ROUND_9.md` command reproduces the final hash; no stale `d0570dc…` remains. No tracked `argument_loans` references.
- Spot-check: `activeLoans`, `throughReference`, `checkReferenceWrite`, `checkAccess` and the M6 corpus appear sound; the findings are test/evidence nits, not analyzer correctness failures.

No repository files were edited or staged. The 9-configuration matrix was not rerun, per instruction; verification used targeted debug/ctest/probes.

Residual risk: the gate log for borrow tests records only the command, not a count; dispatch is proven by source/objdump rather than the log.
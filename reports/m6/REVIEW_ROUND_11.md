I'll start by orienting myself in the repository and reading the review/fix reports.MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 1  MINOR: 1
FINDINGS: M6-R10-1a, M6-R10-1b, M6-R10-3
EVIDENCE: `reports/m6/checks.tsv`, `reports/m6/test_counts.tsv`, `reports/m6/logs/borrow-tests.log`, `reports/m6/M6.diff`, `reports/m6/diff.sha256`

## M6-R10-1a — CRITICAL — New tests are not dispatched; “87 tests” is 80 executed

- File: `tests/unit/borrow_test.cpp:1904`, `:1921`, `:1938`, `:1941`, `:1944`, `:1947` (definitions); `tests/unit/borrow_test.cpp:1990-2072` (`main`)
- Spec: `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md:308-311` (shared/mutable and last-use NLL tests required); `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:200-218`; `AGENTS.md` Required Milestone Loop steps 2–4
- Evidence:
  - The six follow-up functions are only defined. `grep` finds no references outside their definitions; `main` ends after `testStaticSliceCoercionRejected();`.
  - `objdump -d --demangle build/debug/langc_borrow_tests` on `main` shows exactly **80** test call sites. The binary at `build/debug/langc_borrow_tests` (10:02) also executes rc=0.
  - Pre-fix test blob `4c849be903d90a5b214c9fdae70eaf751f86a808` vs staged blob `d796327c0bf575fe45fbcd7aa3776fb32e15b3c6` is **+34 lines only** — exactly the two new test functions, with no `main` change.
  - `reports/m6/logs/borrow-tests.log` records only `$ build/debug/langc_borrow_tests`; it cannot prove 87 tests ran.
  - Probe: staged tree + mutation making `checkReferenceWrite` mutable-loan-only still exits rc=0, because the regression tests never execute.
  - `reports/m6/M6_IMPLEMENTATION.md:45` still claims “87 synthetic typed-MIR tests”.
- Correction: add calls for the six new functions in `main` (do not call the parameterized helper directly; the four wrappers call it). Rerun the gate.
- Acceptance: `main` reaches all six new functions; mutations removing shared-loan handling and ignoring liveness both fail.

## M6-R10-1b — MAJOR — The four carrier-write fixtures are invalid and fail if dispatched

- File: `tests/unit/borrow_test.cpp:1898` and `:1931` (`derefPlace(q, false)` for a mutable `q`); helper assertion at `:1901`; shared test at `:1915` correctly uses `false`
- Spec: `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md:167` (“Reading through a mutable reference is allowed while its mutable loan is active…”), `:292`, `:301`
- Evidence:
  - Wiring the six calls without changing fixtures aborts at `tests/unit/borrow_test.cpp:1901` (`countCode(...,"E0404") == 1`).
  - Instrumented run: `kind=5` Copy count=1; `kind=7` Move count=2:
    - `E0404 span=30..31 msg=write to a borrowed reference carrier`
    - `E0404 span=20..21 msg=conflicting read while place is borrowed`
  - `q = addLocal("q", true, true)` is a mutable reference, so `DerefSharedRef` is the wrong projection. `throughReference` only permits a mutable loan through a mutable deref (`src/analysis/borrow.cpp:719-731`).
  - Copy passes only by accident: `diagnose()` deduplicates by `(code, span, file)` (`src/analysis/borrow.cpp:674-682`), and the Copy carrier-write diagnostic also uses span `20..21`, masking the load diagnostic.
  - Probe with `:1898`/`:1931` changed to `derefPlace(q, true)` and all six calls wired: suite exits rc=0.
- Correction: use `DerefMutableRef` for the mutable `q` at `:1898` and `:1931`; keep `:1915` shared; give each fixture distinct spans so diagnostic dedup cannot hide a second conflict.
- Acceptance: dispatched suite passes; mutation A (drop shared-loan handling) fails `testSharedLoanCarrierWriteConflict` (probe: `:1918`); mutation B (ignore liveness / all loans) fails `testCarrierWriteAfterLastUseAllowed` (probe: `:1935`).

## M6-R10-3 — MINOR — Provenance hash is not reproducible

- File: `reports/m6/FIXES_ROUND_9.md:26`
- Spec: `AGENTS.md` evidence/report requirements; `reports/m6/REVIEW_ROUND_10.md` R10-3
- Evidence:
  - Final excluded diff: `910d2ebcf4d712f5bd32cc35a831620b9b8622697d507e8ca17bb49cd7cc593c` (also `reports/m6/M6.diff` and `reports/m6/diff.sha256`).
  - Code-only diff: `717a5ad22b899632a1c03beeb02c4f99735d4858effcc567f85fcaa67aaa91b3`.
  - Full staged diff: `ac323d00…`; excluding only `M6.diff`: `ac323d00…`; excluding only `diff.sha256`: `910d2eb…`; excluding logs: `592bd6da…`.
  - None equals `d0570dc5b5ddb2593ba47027ff199375691e37d76060316c2d9c44e18175aa30`. Sources are 09:55:33; `FIXES_ROUND_9.md` is 10:18:49; gate timestamp is 10:18:33.
- Correction: record the exact command/exclusions that produce the hash, and state it predates the follow-up report text; or record a reproducible final hash.
- Acceptance: the documented command reproduces the recorded hash from the staged tree.

## Verified and sound

- Diff identity holds: `910d2eb…` matches `reports/m6/M6.diff` and `reports/m6/diff.sha256`; 98 staged paths, 7372-line diff.
- 62/62 rows in `reports/m6/checks.tsv` are PASS; `reports/m6/test_counts.tsv` shows 9 configurations × 16/16 ctest.
- R10-2: no `argument_loans` remains; `clang-tidy -p build/debug src/analysis/borrow.cpp` exits rc=0 (only non-user warnings suppressed).
- The analyzer implementation itself appears correct on intended MIR: with corrected fixtures and the tests wired, the suite passes; both requested mutations are caught.

No files were edited or staged. The 9-config matrix was not rerun; ctest reruns were blocked by the read-only build directory, so ctest results are taken from the recorded gate logs. Residual risk: once wired, the suite must be rebuilt and the gate regenerated, because the current `borrow-tests` PASS is vacuous for the six new cases.
I'll start by orienting in the repo and verifying the diff identity.Diff identity confirmed (M6.diff excludes itself/digest; matches staged tree, hash d20f…). Now reading the normative spec.## Review basis

- **Diff identity:** `sha256(reports/m6/M6.diff)` = `d20f7a9f3b62967d620920dfa11e3a95fb62dcc23b67087157e6bfd8b8a1ae29`, matching `reports/m6/diff.sha256`. `git diff --cached HEAD` excluding `reports/m6/M6.diff` and `reports/m6/diff.sha256` is byte-identical to `M6.diff` (`cmp` clean); 85 files staged, no unstaged changes, `git diff --cached --check` clean.
- **Freshness:** sources 20:12–20:14, logs 04:18:50, `M6.diff` 04:19:18 — logs postdate sources.
- **Evidence:** `reports/m6/checks.tsv` has 62 check rows, all PASS; `test_counts.tsv` has 9 configurations × 16 ctest, and all nine `logs/ctest-*.log` files show `100% tests passed, 0 tests failed out of 16`; 54 `test...` functions exist and all are called. `logs/borrow-tests.log` records only the command line, so the 54 count is source-derived, not log-derived.
- **Reproduction:** I ran the prebuilt `langc_borrow_tests` in `build/debug`, `build/asan-ubsan` and `build/release` (all rc=0). Probes below were compiled against `build/debug` libraries in `/dev/shm`; no repository file was modified or staged.

## Round-3 status

| Finding | Status |
|---|---|
| R1 region/outlives fixed point | **NOT FIXED** — see F1 |
| R2 Copy write through shared ref | **FIXED in code** (`src/analysis/borrow.cpp:854-856`); test gap F6 |
| R3 sibling child access | **PARTIAL** — see F2 |
| R4 fat/slice lifetime evidence | **PARTIAL** — see F4 |
| R5 verifier/init integration | **PARTIAL** — projected store accepted, but new use-after-move regression F3 and missing driver test F5 |
| R6 `childLoan` guard | **FIXED** — `src/analysis/borrow.cpp:121-123` |
| R7 stale comment | **FIXED** — `include/langc/analysis/borrow.h` ends with `analyzeBorrowing`; `include/langc/analysis/ownership.h:37-39` marks compatibility boundaries |
| R8 loop test | **FIXED** — `tests/unit/borrow_test.cpp:572-594` is genuinely backedge-dependent and asserts E0404 |
| R9 post-elaboration verifier | **FIXED** — `src/driver/main.cpp:199` re-runs `verifyInitialization` after elaboration |

## Findings

### F1 — R1 not fixed: region solve is not a carrier fixed point and rejects valid cross-block calls

- **Severity:** CRITICAL
- **File:line:** `src/analysis/borrow.cpp:65`, `:226-233`, `:437`, `:448`, `:1003-1059` (especially `:1017-1028`, `:1036-1048`, `:1050-1059`)
- **Spec:** `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md:212-220` (least fixed point, unsatisfiable constraint is an error), `:230` (step 5); `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:52-56` (outlives constraints in the M6 gate)
- **Evidence:** `Loan.region` is still `loan.id` (`:65`). `solveLiveness` inserts live locals with **empty loan sets** (`state[local];` at `:437,448`), and `solveRegions` only adds a block to a region when the set is non-empty (`:1017-1022`), so every non-parameter/static loan’s region is just its origin block (`:1028`). The transitive closure at `:1036-1048` only appends to `report.outlives`; the E0405 check at `:1050-1059` iterates the original direct constraints, so the closure cannot affect any verdict. The only constraints added are call-result ⊆ argument region (`:226-233`); there is no parameter/static or referent-storage constraint graph.
  Probe: `r = &x` in block 0, `call identity(r) -> res` in block 1, use `res` → **1 diagnostic `E0405: region constraint cannot be satisfied`**. The same call in one block → 0. A valid cross-block call is therefore rejected. No test asserts E0405 from the region solver (all E0405 asserts are storage-death or return cases), and the existing `testFatThroughCallAndRegion` `!outlives.empty()` is satisfied by `:232` during transfer, not by the closure.
- **Correction:** Populate region points from actual carrier liveness (`live_before/live_after` membership, not the empty value sets), add the parameter/static and referent-storage constraints required by §6.3, and make the checked relation the solved fixed point (or make the closure feed the regions used by the check). Remove `region = loan.id` as the region model.
- **Acceptance:** The cross-block probe returns 0 diagnostics; a genuinely unsatisfiable call still emits E0405 with borrow/use labels; a test fails if the fixed-point closure loop is removed.

### F2 — R3 only partially fixed: dereferences through base/parent references still conflict with disjoint loans

- **Severity:** MAJOR
- **File:line:** `src/analysis/borrow.cpp:510-518` (`overlap`), `:655-675` (`hasConflictingChildForAccess`), `:699-710` (`effective` resolution)
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:149` (different roots disjoint unless provenance cannot distinguish), `:151` (different fields disjoint), `:155` (assume overlap only when disjointness cannot be proved), `:170-176` (parent usable except for a conflicting child)
- **Evidence:** Resolution to a loan place happens only when `allowed` contains a loan whose `parent != kNoValue` (`:703-708`). A base loan (`parent == kNoValue`) is never resolved, and the early child check uses raw `overlap` (`:669`). Probes:
  - **S:** `r=&x` (shared), `m=&mut y` (unrelated), read `*r` → **E0404 conflicting read while place is borrowed**. Provenance of `r` is known (`x`), so `x` and `y` are disjoint under §5.3.1.
  - **Q:** `parent=&mut x`, `c0=&mut (*parent).f0`, then write `(*parent).f1` → **E0407 use of suspended parent reference**. Different fields are disjoint under §5.3.3 and the child does not conflict under §5.5.
  - **N2:** the same read of `(*parent).f1` → **E0407**.
  - Controls that must remain: reading through sibling children `*c1`/`*c2` is 0; overlapping children on the same field are E0407; reading the whole `*parent` while a child is live is E0407.
  The first-only resolution at `:703-708` also under-approximates a carrier whose state contains several child loans at a join; it resolves to one arbitrary place instead of all possible places.
- **Correction:** Resolve every dereference through the carrier’s possible loan place(s), including base loans and parent loans, and use the resolved place in both `hasConflictingChildForAccess` and the main active-loan overlap loop. Fall back to conservative overlap only when no provenance is available. For a joined carrier, consider all possible resolved places (union), not the first.
- **Acceptance:** S, Q and N2 return 0; overlapping children and whole-parent access still emit E0407; add all four cases as tests.

### F3 — R5 regression: a projected `Move` through a reference accepts use-after-move of the source

- **Severity:** MAJOR
- **File:line:** `src/analysis/ownership.cpp:362-365`
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:165` (a move is a conflicting access and consumes the source), `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:48-54` (M5 use-after-move/reinitialization gate), M6 ownership-corpus gate
- **Evidence:** The new write-through-reference branch does `requireRead(source)` and then `break` (`:362-365`), so it never calls `markMoved` on the source and never updates destination state. Probe T: initialize `s=7`; `r=&mut x`; `Move s -> *r`; then `Copy t <- s` → `verifyInitialization` OK, `analyzeInitialization(false)` returns **0 diagnostics**. Use-after-move is accepted. The existing borrow test at `tests/unit/borrow_test.cpp:847` uses a projected `Move` but never uses the source afterwards, so it does not catch this.
- **Correction:** After `requireRead`, mark the source moved (or run the normal move accounting) before breaking; keep the destination behind the reference out of the local initialization lattice, and add an ownership regression test.
- **Acceptance:** Probe T emits `E0401 use of moved value` on the later use; the projected-store fixture remains verifier/init-clean when the source is not reused.

### F4 — R4 remains unresolved: fat/slice tests still do not assert pair/loan/region lifetime behavior

- **Severity:** MAJOR
- **File:line:** `tests/unit/borrow_test.cpp:469-486` (`testSliceCoercionCarrier`), `:1106-1134` (`testFatCarrierAcrossControlFlow`), `:1184-1201` (`testFatCarrierReturnAndStorageDead`), `:1237-1249` (`testSliceOutlivesArray`), `:1251-1275` (`testFatThroughCallAndRegion`); `reports/m6/M6_IMPLEMENTATION.md:69`
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:190` (fat reference is one carrier with the same loan set and region), `:316` (pair preservation through assignment, branches, calls, return, `StorageDead`; slice coercion preserves the original loan/region); `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:56`
- **Evidence:** `testSliceCoercionCarrier` asserts only `E0404 == 0` and `carriers == 2`; `testFatCarrierAcrossControlFlow` only copies and counts carriers; `testFatCarrierReturnAndStorageDead` kills the carrier, not the referent; `testFatThroughCallAndRegion` asserts only `E0404==0`, `regions.size()==loans.size()` and `!outlives.empty()`. `testSliceOutlivesArray` asserts `E0405 >= 1`, which comes from the `StorageDead` referent check and does not prove the slice retained its loan/region. Projection array-to-slice is still deferred at `M6_IMPLEMENTATION.md:69` without an owner-approved narrowing.
- **Correction:** Add tests that inspect the slice/fat loan’s region points and loan set through a branch join, call argument/result, return and referent `StorageDead`, and that fail if the pair is split or the slice region is dropped. Either implement projection coercion or record an explicit owner/spec narrowing in the ledger.
- **Acceptance:** The new tests fail on a checker that loses the slice region or splits the pair; projection coercion is supported or explicitly owner-scoped.

### F5 — R5 evidence gap: no driver-level borrow-conflict integration test

- **Severity:** MINOR
- **File:line:** `tests/unit/borrow_test.cpp:1` (borrow-only tag), `:1202-1216` (`testPipelineVerifierClean`); `src/driver/main.cpp:178-195`
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:226-234` (pass order and verifier), M6 gate “full ownership checker corpus”
- **Evidence:** The corpus is now explicitly tagged borrow-only, and the driver correctly collects borrow diagnostics (`main.cpp:181-195`), but the only verifier→init→borrow pipeline test is clean-only (`testPipelineVerifierClean`). No end-to-end synthetic MIR test exercises a borrow conflict and checks the converted driver diagnostic, which R5’s acceptance required.
- **Correction:** Add a driver/MIR integration fixture with at least one borrow conflict, or extend the pipeline harness to assert the diagnostic conversion path.
- **Acceptance:** A conflict fixture reaches `analyzeBorrowing` through the driver-facing pipeline and surfaces E0404/E0405 with labels.

### F6 — R2 test gap: accepted Copy through `&mut` is not tested

- **Severity:** MINOR
- **File:line:** `tests/unit/borrow_test.cpp:1217-1236` (`testCopyWriteThroughSharedReferenceConflicts`)
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:165-168`; R2 acceptance in `reports/m6/REVIEW_ROUND_3.md:44-45`
- **Evidence:** The code now accepts a Copy store through `&mut` (probe R: 0 diagnostics), but the test covers only the shared-reference rejection. `FIXES_ROUND_3.md:9-10` claims “mutable accepted”; there is no regression test for it.
- **Correction:** Add the accepted `&mut` Copy case to the same test.
- **Acceptance:** Shared-reference store emits E0404; mutable-reference store emits 0; both are asserted on the same fixture.

### F7 — Verifier can index out of bounds on malformed slice-coercion MIR

- **Severity:** MINOR (hardening/safety)
- **File:line:** `src/mir/mir.cpp:466-472`
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:226-234` (MIR verifier)
- **Evidence:** The `slice_coercion` clause indexes `function.locals[inst.source_place.local]` without first requiring `source_place.root == Local` and `local < locals.size()`. A malformed `BorrowShared` with a `Static` root and `slice_coercion=true` can read out of bounds instead of throwing the intended `"MIR borrow instruction is malformed"`.
- **Correction:** Guard the root/local before indexing in the slice clause (as the earlier disjunct does).
- **Acceptance:** A negative verifier test passes a static-root slice-coercion instruction and gets a `runtime_error`, not ASan/UBSan failure.

---

MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 4  MINOR: 3
FINDINGS: F1 `src/analysis/borrow.cpp:65,226-233,437,448,1003-1059`; F2 `src/analysis/borrow.cpp:510-518,655-675,699-710`; F3 `src/analysis/ownership.cpp:362-365`; F4 `tests/unit/borrow_test.cpp:469-486,1106-1134,1184-1201,1237-1275`, `reports/m6/M6_IMPLEMENTATION.md:69`; F5 `tests/unit/borrow_test.cpp:1,1202-1216`; F6 `tests/unit/borrow_test.cpp:1217-1236`; F7 `src/mir/mir.cpp:466-472`
EVIDENCE: reports/m6/M6.diff; reports/m6/diff.sha256; reports/m6/M6_IMPLEMENTATION.md; reports/m6/FIXES_ROUND_3.md; reports/m6/REVIEW_ROUND_3.md; reports/m6/checks.tsv; reports/m6/test_counts.tsv; reports/m6/run_checks.out; reports/m6/logs/; independent probes in `/dev/shm` (probe3/probe4/probe5)

No `OWNER_BLOCKER`: all findings are ordinary in-scope defects or evidence gaps. I did not modify or stage any repository file.
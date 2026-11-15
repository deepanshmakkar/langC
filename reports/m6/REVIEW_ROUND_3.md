I'll start by orienting in the repository and verifying the diff claims before reviewing substance.The digest does not match the current index. Investigating the drift precisely.Digest verified (equal to staged tree excluding `reports/m6/diff.sha256`; M6.diff untracked, no unstaged changes, `--check` clean). Now the normative requirements.**Review basis**
- Diff identity verified: staged tree excluding `reports/m6/M6.diff` and `reports/m6/diff.sha256` hashes to `2587d86b9975f954b2a8cb0c011d391cb7eb82256067e4b214f15c2356015ed5`; `M6.diff` and `diff.sha256` match; `git diff --cached --check` clean; no unstaged source changes.
- Evidence is fresh relative to sources: sources 19:24–19:28, binaries 19:38, logs 19:50, `M6.diff` 19:50:18. No drift found.
- 50 `test...` functions exist and all 50 are called in `tests/unit/borrow_test.cpp:1186-1237`. `langc_borrow_tests` passes in `build/debug` and `build/asan-ubsan`. I could not run `ctest` because the repository filesystem is read-only for this reviewer, so the 9-config/62-check claims remain only partially independently reproduced.
- Probes below were built against the staged `build/debug` libraries in `/dev/shm`; no repository files were changed.

**Round-2 status**

| Finding | Status |
|---|---|
| C1 mutable call-result alias | FIXED — argument sets are snapshotted before consumption (`src/analysis/borrow.cpp:202-235`); `testMutableCallResultAlias` asserts E0404. |
| C2 moved-carrier reborrow crash | PARTIAL — E0402 is now emitted before child creation (`:775-777`), but the claimed `childLoan` bounds guard is absent (`:111`); see R6. |
| M1 parameter forwarding/move | FIXED — `testParameterForwardAndMove` asserts forwarding clean and second move E0402. |
| M2 disjoint child reborrows | PARTIAL — child *creation* is fixed, but access through a sibling child still falsely conflicts; see R3. |
| M3 region/outlives fixed point | NOT FIXED — see R1. |
| M4 bounds operands | FIXED for base/index/length initialization and reference-index rejection; proof remains an opaque token, with dominance correctly deferred to M8. |
| M5 static-root borrow | FIXED — `testStaticBorrowVerified` runs both verifier and analysis. |
| M6 fat/slice lifetime evidence | PARTIAL — still count-only tests; see R4. |
| M7 evidence freshness | FIXED — logs postdate sources and digest matches. |
| m1 shared child/parent read | FIXED — `testSharedChildParentRead` and access-aware child conflict check. |
| m2 diagnostic dedup | FIXED for distinct codes; dedup now includes code+span+file. |
| m3 old borrow API | PARTIAL — stale dangling comment and production boundary remain; see R7. |
| m4 test exactness | PARTIAL — improved, but loop NLL remains vacuous; see R8. |
| m5 proof-token metadata | PARTIAL but acceptable for M6; verifier token is not range-checked as a local; M8 owns proof identity/dominance. |
| m6 return/carrier consistency | FIXED — return kind/mutability/fatness checked at `src/analysis/borrow.cpp:932-936`; regression test added. |
| m7 pass order | PARTIAL — order is now correct, but post-elaboration MIR verification is missing; see R9. |

---

## CRITICAL

### R1 — Region/outlives constraints are metadata only; the required least fixed point is absent
`include/langc/analysis/borrow.h:25,40`; `src/analysis/borrow.cpp:65,223-229`
- **Spec:** `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md:212-220` and `:230` require region variables, outlives constraints, a least-fixed-point solve, and a compile error when a constraint is unsatisfiable. `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:54-56` includes outlives constraints and lifetime tests in the M6 gate.
- **Evidence:** `Loan.region` is assigned `loan.id` (`borrow.cpp:65`), so it is a loan identity, not a region variable. `BorrowReport.outlives` is appended at `:223-229` but never read by the checker; the only read in the tree is the assertion at `tests/unit/borrow_test.cpp:983`. There is no region constraint graph, no fixed-point iteration, no call-site signature lifetime mapping, and no unsatisfiable-region diagnostic. `M6_IMPLEMENTATION.md:63` documents this conservative narrowing; documentation is not a gate waiver.
- **Correction:** Implement abstract region variables and constraints (local borrow ≤ referent storage; parameter/static outlives result; call argument outlives callee parameter region), solve them to a least fixed point, and reject unsatisfiable constraints with E0405 plus borrow/use labels. Remove `region = id` as a substitute.
- **Acceptance:** Tests for explicit and elided lifetimes, a call result tied to a mutable parameter surviving exactly as long as that parameter, an escaping call result rejected E0405, and an unsatisfiable argument-outlives-result call rejected. A test must fail if the fixed-point solve is removed.

### R2 — A write through a shared reference encoded as `Copy` bypasses conflict checking
`src/analysis/borrow.cpp:825-842`
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:165` (write conflicts with every overlapping live loan) and `:168` (ordinary direct write/read with a live mutable loan rejected); `:193` requires copy/assignment propagation.
- **Evidence:** Probe5: `r = &x` (shared), initialized `y`, `Copy` with `lhs=y`, `dest=kNoValue`, `dest_place=deref(r)`, `verifyInitialization` OK, then `analyzeBorrowing` returns **0 diagnostics**. The same store encoded as `Move` correctly returns `E0404 conflicting write while place is borrowed`. The destination check at `:837` is gated on `inst.dest != kNoValue && !isReferenceLocal(inst.dest)`, so a projected `dest_place` whose base is a reference local is never checked. `verifyInitialization` accepts this shape.
- **Correction:** Check the destination place independently of `inst.dest`: whenever `dest_place.local != kNoValue` and either the base is non-reference or it has projections, run `checkAccess(dest_place,"write",...)`. Mirror the `Move` destination logic at `:851-853`.
- **Acceptance:** A Copy store through `&T` emits E0404; a Copy store through `&mut T` is accepted; a regression test covers both, and the same test fails on the current code.

## MAJOR

### R3 — Access through one disjoint reborrow child conflicts with its live sibling
`src/analysis/borrow.cpp:503-519,692-711`
- **Spec:** `02:150-155` (different fields are disjoint), `:164` (only overlapping mutable pairs conflict), `:172-176` (multiple children, parent unusable while a *conflicting* child is live), and `REVIEW_ROUND_2.md` M2 acceptance (“accesses through disjoint children do not conflict”).
- **Evidence:** Probe6: `parent=&mut x; c1=&mut (*parent).f0; c2=&mut (*parent).f1; read *c1; read *c2` → `E0404 @20: conflicting read while place is borrowed`. `overlap` returns true for different roots whenever either side has a deref (`:503-506`); `checkAccess` compares the bare `*c1` root against child `c2`’s loan place instead of resolving the carrier to its child-loan place. `testDisjointChildReborrows:986-1010` only creates children and moves a carrier; it never accesses through a sibling. The child creation fix therefore did not satisfy the M2 access requirement.
- **Correction:** Resolve an access through a reference carrier to that carrier’s possible loan place(s) before overlap/conflict checks, or explicitly skip sibling child loans whose composed places are disjoint from the accessed child place. Preserve E0404/E0407 for overlapping children and parent access.
- **Acceptance:** Probe6 returns 0 diagnostics; reading through `c1` and `c2` in either order is clean; overlapping children on the same field still fail; add the test.

### R4 — Fat-reference/slice tests still assert only carrier counts, not pair/loan/region lifetime behavior
`tests/unit/borrow_test.cpp:458-474,1090-1117,1168-1184`
- **Spec:** `02:190` (fat pointer/length are one inseparable carrier with the same loan set and region), `:316` (pair preservation through assignment, branches, calls, return and `StorageDead`; slice coercion preserves the original loan/region), and `08:56` (M6 gate).
- **Evidence:** `testSliceCoercionCarrier` asserts only `E0404==0` and `carriers==2`; there is no lifetime/region assertion and no referent-storage-death case. `testFatCarrierAcrossControlFlow` only copies a fat local in both branches and counts carriers; it never dereferences, passes to a call, returns, or kills the array. `testFatCarrierReturnAndStorageDead` returns a static fat reference and kills the *carrier*, not the referent; it does not test a slice outliving its array. Projection array-to-slice is documented deferred; that narrowing is not owner-approved and is not backed by a lifetime test.
- **Correction:** Add tests that carry a fat reference through a branch join, a call argument/result, and a return, assert the same loan set/region for both logical components, and assert E0405 when the referent array dies while the slice remains live. Either implement projection array-to-slice or record an explicit owner/spec narrowing.
- **Acceptance:** The named lifetime tests fail on a checker that splits/drops the pair or loses the slice region; projection coercion is either supported or explicitly scoped by the owner.

### R5 — The borrow corpus is not valid end-to-end MIR; most fixtures bypass the verifier and initialization pass
`tests/unit/borrow_test.cpp:831-859`; `src/analysis/ownership.cpp:352-356`; `src/driver/main.cpp:176-181`
- **Spec:** `02:226-234` (required pass order and verifier), `AGENTS.md` milestone evidence, M6 gate “full ownership checker corpus”.
- **Evidence:** Probe4 on the `testMutableReborrowChildAccessAllowed` shape (projected `Move` destination through a reference) produced `init diags=2 | E0401: invalid local | E0403: partial move is not supported`, while `analyzeBorrowing` returned 0. The test’s `Copy` load also has `lhs=kNoValue` (`borrow_test.cpp:844-850`), which `verifyInitialization` rejects as “MIR missing operand” (`src/mir/mir.cpp:445-447`). Only `testBoundsCheckAccepted` and `testStaticBorrowVerified` call the earlier verifier/initialization stage; the rest call `analyzeBorrowing` directly. The write-through-reference operation cannot reach borrow analysis through the driver because ownership rejects every projected `Move` as E0403 before `analyzeBorrowing` runs.
- **Correction:** Make the borrow corpus verifier/init-clean, or add a clearly labeled borrow-only harness plus a driver-level reference-MIR integration test. Support writes through references in ownership (or document and test the deliberate pass boundary) so projected stores are not rejected as partial moves.
- **Acceptance:** Every corpus fixture either passes `verifyInitialization` + `analyzeInitialization(false)` or is explicitly tagged borrow-only; an end-to-end synthetic MIR driver test exercises at least one borrow conflict; the projected-store shape no longer dies as E0403 before borrow analysis.

## MINOR

### R6 — C2 fix overstates the `childLoan` bounds guard
`src/analysis/borrow.cpp:104-120`
- **Spec:** `REVIEW_ROUND_2.md` C2 correction/acceptance; `FIXES_ROUND_2.md` claims “`childLoan` bounds-guards the parent id.”
- **Evidence:** `:111` still does `const Loan parent_loan = report.loans[parent];` with no `parent < report.loans.size()` check. Safety depends on call-site filters at `:163` and `:775-784`. The crash regression is fixed, but the claimed guard is not present.
- **Correction/acceptance:** Either add the guard or remove the claim; retain the E0402 regression test and run ASan/UBSan on it.

### R7 — Stale production-facing borrow comment remains
`include/langc/analysis/borrow.h:45-47`; `include/langc/analysis/ownership.h:41`; `src/analysis/ownership.cpp:791`
- **Spec:** `REVIEW_ROUND_2.md` m3; M6 API boundary.
- **Evidence:** `borrow.h` ends with a comment saying “this method now only runs…” but declares no method; `checkBorrowing` remains a production declaration in `ownership.h` and is used by `tests/unit/ownership_test.cpp:975,984,1005`.
- **Correction/acceptance:** Remove the dangling comment and either mark the `ownership.h` boundary explicitly as a compatibility/test helper or remove it after migrating tests.

### R8 — The loop NLL test does not depend on the backedge
`tests/unit/borrow_test.cpp:561-577`
- **Spec:** `02:230-231`, `:197` (loops use a worklist fixed point), M6 gate “branch/loop NLL”.
- **Evidence:** The body writes `x` while `r` is live and then copies `y=r`; `r=&x` and the write conflict in the same body, so a straight-line version would also emit E0404. The backedge does not create the tested liveness fact.
- **Correction/acceptance:** Build a case where the loan is created in a preheader, the carrier is used only on the backedge/after the loop, and the conflict exists only if loop-carried liveness is solved; assert E0404 only in that configuration.

### R9 — MIR verifier is not re-run after drop elaboration
`src/driver/main.cpp:196-203`; `spec/.../02_OWNERSHIP_AND_BORROW_CHECKER.md:234`
- **Spec:** §6.4 step 9 requires drop-flag/drop elaboration and “run the MIR verifier again.”
- **Evidence:** The driver runs `verifyInitialization` at `:160`, then `analyzeInitialization(false)`, borrow analysis, and `analyzeInitialization(true)` at `:196`; after elaboration it calls `checkDrops` and builds SSA, but never reruns `verifyInitialization`. Inserted `Drop` instructions are therefore not structurally verified.
- **Correction/acceptance:** Re-run `verifyInitialization` after elaboration (and borrow checks if inserted drops use references), or document/test why the Copy-only M5 subset makes this unreachable.

---

These are in-scope implementation/evidence defects, not owner decisions or specification conflicts. No `OWNER_BLOCKER` is warranted.

MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 3  MINOR: 4
FINDINGS: R1, R2, R3, R4, R5, R6, R7, R8, R9
EVIDENCE: reports/m6/M6_IMPLEMENTATION.md; reports/m6/REVIEW_REQUEST.md; reports/m6/REVIEW_ROUND_2.md; reports/m6/FIXES_ROUND_2.md; reports/m6/checks.tsv; reports/m6/test_counts.tsv; reports/m6/logs/; reports/m6/M6.diff; reports/m6/diff.sha256; independent probes in /dev/shm (probe4/probe5/probe6)
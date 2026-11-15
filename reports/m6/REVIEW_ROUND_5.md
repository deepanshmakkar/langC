I'll start by orienting myself in the repository and verifying the diff identity before reviewing anything.**MILESTONE: M6**
**VERDICT: NEEDS_CHANGES**
**CRITICAL: 1  MAJOR: 5  MINOR: 4**
**FINDINGS:** R1 `src/analysis/borrow.cpp:839-863`, `src/mir/mir.cpp:466-472`, `tests/unit/borrow_test.cpp:1406-1431` · R2 `src/analysis/borrow.cpp:903-914` · R3 `src/analysis/borrow.cpp:963-1005` · R4 `src/analysis/borrow.cpp:1029-1090` · R5 `src/analysis/borrow.cpp:1057-1074` · R6 `reports/m6/REVIEW_REQUEST.md:11` · R7 `src/analysis/borrow.cpp:712-713,819,985` · R8 `tests/unit/borrow_test.cpp:1353-1389` · R9 `src/analysis/borrow.cpp:185-197` · R10 `src/analysis/borrow.cpp:839-847`, `src/analysis/ownership.cpp:808-813`
**EVIDENCE:** `reports/m6/M6.diff` (sha256 `c73a5eb6a5696eb6d6443d7cdf270f55d8cf7279e7a57a474b76074a9beaa7b6`, 307191 bytes = `git diff --cached` excluding self/digest; 86 staged files, worktree clean, 0 untracked), `reports/m6/checks.tsv` (62/62 PASS), `reports/m6/test_counts.tsv` (9×16), `reports/m6/logs/`, independent probes compiled against the staged sources (no repo writes).

## Prior findings — independently confirmed/refuted

| ID | Status | Independent evidence |
|----|--------|----------------------|
| F1 | **REFUTED** | Regions from live carriers/copies and cross-block calls work, but the outlives closure is not a fixed point and the constraint E0405 is unreachable. Full 63-test suite passes with the closure loop disabled (patched `bool changed = false` at `borrow.cpp:1057` → exit 0). The asserted "transitive" pair in `testRegionOutlivesClosure` (`borrow_test.cpp:1433-1470`) is the direct call-2 constraint `(R2,R0)`. |
| F2 | CONFIRMED | Probes with the child genuinely live: disjoint parent field `(*parent).f1` → 0 diags; sibling `(*parent).f0` → E0407; whole-parent Move → E0407. Tests themselves are weak (R8). |
| F3 | CONFIRMED at pipeline level | `ownership_test.cpp:400-425` asserts E0401; the borrow analysis still loses projected moves (R9), but the driver rejects first. |
| F4 | PARTIALLY | Fat pair/call/return/StorageDead tests are meaningful; the slice-projection sub-claim encodes the defect in R1 (`testSliceProjectionCoercion` asserts an element loan and non-empty projections). |
| F5 | CONFIRMED | `testPipelineBorrowConflict` + `main.cpp:158-203` order verify → init(false) → borrow; E0404 = 1. |
| F6 | CONFIRMED | `testCopyWriteThroughMutableReferenceAccepted`; control probe (write through `&`) gives E0404. |
| F7 | CONFIRMED as stated | `mir.cpp:466-472` rejects a static/non-array/wrong-length slice source; `testStaticSliceCoercionRejected` passes. The guard is incomplete for projections (R1). |

## Findings

### R1 — CRITICAL: slice-coercion loan covers one element, not the array/range; aliasing accepted
- **file:line:** `src/analysis/borrow.cpp:839-863` (loan place is `inst.source_place`; conflict test uses `overlap(inst.source_place, loan.place)`), `src/mir/mir.cpp:466-472` (verifier accepts a projected array place), `tests/unit/borrow_test.cpp:1406-1431` (test borrows `indexPlace(array,0)` and asserts `loan.place.projections` non-empty).
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md:51` ("the place is a fixed array"), `:316` ("slice coercion preserves the original loan/region"), §5.3 overlap; `SCOPE.md:410` (slice coercions); M6 gate `08...:54-56`.
- **Evidence:** probe: `array[4]`; `BorrowShared(slice, a[0], slice_coercion, len 4)`; copy `keep←slice` (kept live); `BorrowMutable(m, a[1])` → **0 diagnostics**. Same-element control (`a[0]`) → E0404@10, so the conflict machinery works; the miss is the recorded place. Init-clean, verifier accepts.
- **Correction:** require `inst.source_place.projections.empty()` in the slice-coercion verifier guard, and record the loan over the whole array (or model the `[0,len)` range in `overlap`). Update the test to borrow `localPlace(array)` and assert no projections.
- **Acceptance:** `verifyInitialization` rejects `BorrowShared(slice, a[0], slice_coercion)`; with the loan over `a`, both `&mut a[1]` and a write to `a[1]` while the slice is live produce E0404; the regression test asserts the whole-array loan place.

### R2 — MAJOR: StorageDead over-strict — valid programs rejected (E0402 / E0407)
- **file:line:** `src/analysis/borrow.cpp:903-914` (`StorageDead` calls `checkAccess(..., "drop")`); `:709-715` (sentinel E0402 ignores liveness); `:199-202` (state clear).
- **Spec:** `02...:88` ("StorageDead(local) is legal only after required drops and when no safe loan **of the local** remains live"), `:206` (StorageDead is not a use), §5.5.
- **Evidence (end-to-end, init=0, verifier ok):**
  - `move q←r; StorageDead(r)` → borrow **E0402@23** (a moved-out reference's storage ending is legal).
  - `a=&mut x; c=&mut *a (reborrow); StorageDead(a); use c` → borrow **E0407@23**. `c`'s referent is `x`; `a` is not borrowed; ending `a`'s storage is legal.
- **Correction:** do not run the access/suspension checks for `StorageDead` (drop the `checkAccess(...,"drop")` call and the sentinel E0402 path); keep the referent-death E0405 loop only.
- **Acceptance:** both probes → 0 diagnostics; `testSliceOutlivesArray` (referent death) still E0405; add both legal shapes as regressions.

### R3 — MAJOR: StorageDead before Return defeats the escape check in the borrow report
- **file:line:** `src/analysis/borrow.cpp:963-1005`, esp. `980-983` (`state.find(term.value)` empty → return); `:199-202`.
- **Spec:** `02...:230` step 8, §6.2 ("returned reference is live through the return terminator"); gate "escaping reference rejection".
- **Evidence:** `r=&x; StorageDead(r); Return(r)` (result reference) → `analyzeBorrowing` returns **0 diagnostics**; the same program without `StorageDead` → **E0405@90**. `verifyInitialization` accepts the MIR. The driver currently masks this because `analyzeInitialization(false)` reports E0401@90 first, so it is latent in the API, not end-to-end unsound.
- **Correction:** make the return check use the terminator's live-in provenance, or reject Return of a storage-dead local in the MIR verifier.
- **Acceptance:** the probe reports E0405 (or the verifier rejects the MIR); add a regression test.

### R4 — MAJOR: `solveRegions` is global across functions (spurious E0405, wrong regions)
- **file:line:** `src/analysis/borrow.cpp:1029-1090` (loops **all** `report.loans` and `report.outlives` using the current function's blocks), `:1120-1127` (one shared report).
- **Spec:** `02...:220` ("solve constraints to a least fixed point"), `:230` step 5, §6.3.
- **Evidence:** f1 (`r=&array; call identity(r)→r1; copy y←r1; return`) + f2 (two empty blocks) → **E0405=1** at f1's call span (50-51); f1 alone → 0. `report.regions` after analysis reflects only the *last* function's blocks, keyed by global loan ids.
- **Correction:** solve regions/outlives per `FunctionAnalysis` (snapshot that function's loans/constraints; store per-function region tables).
- **Acceptance:** two-function probe → 0 diagnostics; per-function regions; an unsatisfiable per-function pair still yields E0405; add the two-function regression.

### R5 — MAJOR: F1's "fixed point"/"E0405 on solved relation" is not genuine
- **file:line:** `src/analysis/borrow.cpp:1057-1074` (derived pairs never fed back); `:1076-1086`; `tests/unit/borrow_test.cpp:1433-1470`; `reports/m6/FIXES_ROUND_4.md:5-7`.
- **Spec:** `02...:220`, `:230` step 5.
- **Evidence:** patched closure (`changed = false`) → all 63 tests pass (exit 0). By construction constraints are star-shaped: `state[dest]` receives the call loan only when the call has **no** reference arguments, so a call loan never appears as a `longer` term and no composition can ever fire. The constraint check is therefore dead (result carrier's live blocks are always contained in the argument loan's region), and `testRegionOutlivesClosure`'s pair is direct.
- **Correction:** implement a real least fixed point over a fed-back relation and add a test that fails when composition is removed (genuine 3-link chain or an unsatisfiable pair); remove the overstated claim from `FIXES_ROUND_4.md`.
- **Acceptance:** closure-disabled build fails at least one test; report text matches behavior.

### R6 — MAJOR: missing round-4 review artifact
- **file:line:** `reports/m6/REVIEW_REQUEST.md:11` (cites `FIXES_ROUND_3.md` and `REVIEW_ROUND_4.md`), `reports/m6/` (no `REVIEW_ROUND_4.md`); `AGENTS.md` step 4.
- **Evidence:** `ls reports/m6/*.md` → REVIEW_ROUND_1..3 only; the round-4 verdict/F1–F7 text cannot be traced to its source. `FIXES_ROUND_4.md` claims "Reviewed hash d20f7a9…" but the review itself was not saved.
- **Correction:** save the actual round-4 review result and fix the request's input list (`FIXES_ROUND_4.md`).
- **Acceptance:** `reports/m6/REVIEW_ROUND_4.md` present with the verdict and F1–F7; request points to the right files.

### R7 — MINOR: E0402 diagnostics lack the required origin
- **file:line:** `src/analysis/borrow.cpp:712-713`, `:819`, `:985` (no labels/notes; only the offending span).
- **Spec:** `02...:299`, `:301` (every diagnostic includes the origin move/borrow/assignment; secondary labels show loan origin/conflicting access).
- **Correction:** record the move span per carrier (sentinel with origin) and attach it; add label assertions.
- **Acceptance:** E0402 diagnostics carry the move-origin label.

### R8 — MINOR: F2 disjoint-field tests are vacuous
- **file:line:** `tests/unit/borrow_test.cpp:1353-1372` (`testDisjointParentFieldAccess`), `:1373-1389` (`testReadDisjointParentField`) — the child reborrow is never used, so it is not live and the assertions hold even without the disjointness logic.
- **Correction:** keep the child live (e.g., `move out←child` after the access), matching my probe.
- **Acceptance:** the tests fail if `overlap` treats sibling fields as conflicting; they pass now (probe 0/1/1 confirms behavior).

### R9 — MINOR: projected Move not tracked in the borrow transfer
- **file:line:** `src/analysis/borrow.cpp:185-197` (`if (!isReferenceLocal(dest) || !inst.dest_place.projections.empty()) return;` — source never marked moved).
- **Evidence:** `*r = s` (both `&mut`) then use `s` → borrow report 0 diagnostics; init pass yields E0401, so the pipeline rejects. The borrow report is incomplete and `M6_IMPLEMENTATION.md`'s E0402 claim does not hold for projected moves.
- **Correction:** mark the projected source moved in `transfer` (or document the borrow/init split explicitly).
- **Acceptance:** a borrow-level test for projected-move use-after-move (E0402) or an explicit documented boundary.

### R10 — MINOR: duplicated slice guard with the wrong code; lossy compatibility shim
- **file:line:** `src/analysis/borrow.cpp:839-847` (malformed slice coercion → E0404 "conflicting borrow", duplicating the verifier and a non-conflict code); `src/analysis/ownership.cpp:808-813` (`checkBorrowing` throws only the first message, dropping code/span/labels).
- **Correction:** delete the unreachable guard or make it a verifier-only error; convert the full first diagnostic in the shim.
- **Acceptance:** no unreachable duplicate; shim preserves the diagnostic.

## Gate / evidence verification

- **Diff identity:** `git diff --cached -- . ':(exclude)reports/m6/M6.diff' ':(exclude)reports/m6/diff.sha256'` = 307191 bytes, sha256 matches `reports/m6/diff.sha256`; 86 staged files; no unstaged/untracked changes.
- **Checks:** `checks.tsv` 62/62 PASS (61 rc 0, one expected rc 2 for the negated `nm | grep` check); covers format, clang-tidy, version/help/contracts, sema/ssa/ownership/borrow unit tests, m2/m3/m4 e2e + differential, sanitizer instrumentation, ctest presets, diff check.
- **Configs:** `test_counts.tsv` 9 configs × 16 ctests, all "100% tests passed, 0 tests failed out of 16"; `ctest-gcc-debug.log` enumerates `langc_borrow_tests`.
- **Borrow tests:** exactly 63 test functions and 63 unique calls in `main()` (script-checked); binary exit 0. The log contains only the command line, so the count is source-derived.
- **Freshness:** sources ≤ 04:50:58; binaries 04:57; checks/logs 05:08:17; diff 05:08:20 — evidence postdates the staged sources.
- **M1–M5:** all sema/ssa/ownership/frontend/m2/m3/m4/version checks pass; the M6 additions do not alter source-level lowering (frontend cannot emit references yet).
- **Process:** `REVIEW_ROUND_4.md` missing (R6); reviewer did not modify or stage any repository file; probes were built in `/dev/shm` against the staged sources.

One-line status: M6 rejected — 1 critical slice-lifetime soundness hole, 5 major (two StorageDead rejections, cross-function regions, the non-fixed-point outlives claim, missing round-4 evidence), 4 minor.

Skipped: full re-run of the 9-config gate (repo read-only; logs/source were verified instead) and a physical fat-pair layout check (deferred to M8 per `M6_IMPLEMENTATION.md`). Risk to note: the R1 slice aliasing is accepted end-to-end (init-clean, verifier-ok), so do not ship M6 until it is rejected.
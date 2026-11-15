I'll start by reading the project instructions and the review scope.MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 7  MINOR: 7
FINDINGS: C1, C2, M1–M7, m1–m7

**Review target:** `reports/m6/M6.diff` (SHA-256 `5b6eaa447a3746f55e7eb8afbd4eff310719cb1c3280eb9a46f813281244662d`). Diff identity passes: the staged diff excluding `M6.diff`/`diff.sha256` is byte-identical and has the same digest. However, the worktree has **drifted after the reviewed diff** (see M7); all code line references below are to the **staged blob**, not the current worktree.

**Independent checks performed**
- Extracted the index with `git checkout-index` to a writable tree and built it with GCC Debug: build rc 0; `ctest` 16/16 passed; `langc_borrow_tests` and `langc_ownership_tests` exit 0 (39 tests).
- Ran synthetic-MIR probes against that staged build. Results: moved reborrow → segfault (139); mutable-call alias → 0 diagnostics; `&mut` parameter forwarding/move → E0404; disjoint-field child reborrows → E0407; static borrow → verifier exception; uninitialized BoundsCheck operands → verifier accepted and `analyzeInitialization` 0 diagnostics; reference-typed bounds index → accepted.
- Did not independently rerun all 9 compiler/configuration combinations, format, clang-tidy or sanitizer checks. The recorded logs cannot be tied to the reviewed diff (M7).

---

## CRITICAL

### C1 — Mutable-reference call results lose their loan set; use of the referent is unsoundly accepted
`src/analysis/borrow.cpp:187-210` (staged)
- **Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md` §5.2 (carrier propagates its loan set), §6.2 (a call result tied to an input lifetime receives that input’s loan set), §7.
- **Evidence:** Staged-build probe `mut_call_alias`: `p = &mut x; res = g(p); read x; use *res` → **0 diagnostics**. The call transfer marks every mutable reference argument `{kMovedReference}` at lines 194-196 **before** unioning arguments into the destination at 202-206, then erases the sentinel at 207. The result therefore inherits no loan from an exclusive argument and falls back to the local `call_loans` loan at 208-210. Reading `x` while `res` may alias it must be E0404.
- **Correction:** Snapshot each argument’s loan set before consuming exclusive arguments; propagate those sets to the call destination; mark exclusive arguments moved only after propagation. Do not erase exclusive-argument loans from the result. If no precise signature mapping exists, conservatively union all reference-argument loans.
- **Acceptance:** `mut_call_alias` emits E0404 at the direct `x` access; writing `x` while `res` is live emits E0404; a return tied to a `&mut` parameter has no false E0405; the shared-argument case still emits E0404 on write.

### C2 — Reborrow of a moved carrier indexes out of bounds / segfaults instead of E0402
`src/analysis/borrow.cpp:723-731` and `:90-97` (staged)
- **Spec:** `02` §5.5 (reborrow parent/child must be verified), §6.4, §10 (`E0402` use-after-move, `E0407` invalid reborrow).
- **Evidence:** Staged-build probe `moved_reborrow`: `parent = &mut x; move tmp, parent; child = &mut *parent` → **segmentation fault (exit 139)**. The reborrow branch accepts a non-empty carrier state but does not reject `kMovedReference`; `childLoan` then does `report.loans[parent]` with `parent == UINT32_MAX`. Ordinary moved use correctly emits E0402 (`moved_plain_use` probe).
- **Correction:** Reject `kMovedReference` in the reborrow branch with E0402 before any child-loan creation; bounds-check `parent < report.loans.size()` in `childLoan`; never allow the sentinel into loan-producing paths.
- **Acceptance:** Probe returns exactly E0402, no crash; ASan/UBSan clean; regression test added.

---

## MAJOR

### M1 — Direct use/move/forwarding of an exclusive reference parameter conflicts with its own placeholder loan
`src/analysis/borrow.cpp:243-250`, `:623-665`, `:793-803`, `:823-830` (staged)
- **Spec:** `02` §5.4, §7; `FIXES_ROUND_1.md` M7 claims exclusive arguments are consumed and later use is E0402.
- **Evidence:** Parameter loans are created with `place = localPlace(parameter)` (`:247-250`). `checkAccess` therefore sees the carrier local overlap its own mutable loan. Probes: forwarding a `&mut` parameter to a call → `E0404 [40,41) conflicting read while place is borrowed`; moving a `&mut` parameter to another local → `E0404 [30,31) conflicting move while place is borrowed`; `mut_call_return` → E0404 at the call plus E0405. `testMutableCallArgumentConsumed` uses a local `&mut x` (loan place `x`), so it misses the parameter self-overlap.
- **Correction:** When accessing the carrier itself (call argument, move, return), exclude that carrier’s own loans from the conflict set, or model parameter loan places as unknown pointees rather than the parameter local. Keep the post-consumption `{kMovedReference}` → E0402 behavior.
- **Acceptance:** Forwarding a `&mut` parameter and moving it to another exclusive local produce 0 diagnostics; later use after the move produces E0402; tests cover both.

### M2 — Disjoint-field reborrow children are rejected with E0407
`src/analysis/borrow.cpp:593-601`, `:728-734`, `:473-475` (staged)
- **Spec:** `02` §5.3 (different fields disjoint), §5.4 (only overlapping mutable pairs conflict), §5.5; M6 gate “disjoint-field loans”.
- **Evidence:** Staged probe `disjoint_child_reborrows`: `p = &mut x; c1 = &mut (*p).f0; c2 = &mut (*p).f1` → `E0407 [31,32) parent reference is already suspended by a live reborrow`. `hasConflictingChild` checks only `loan.parent == parent`, not place overlap. `testDisjointFieldsAllowed` uses base borrows, not child reborrows. Even if creation were fixed, `overlap` treats different-root deref accesses as overlapping (`:473-475`), so access through sibling children would still conflict.
- **Correction:** Make child-conflict checking overlap-aware (compose child places as M4 did, then compare places); allow multiple live children of one parent when their loan places are disjoint. For access conflicts through a child, compare the carrier’s loan place/provenance rather than the bare `*child` root.
- **Acceptance:** Disjoint child reborrows produce 0 diagnostics; overlapping child reborrows still produce E0404/E0407; accesses through disjoint children do not conflict.

### M3 — No region/outlives fixed point or call-site lifetime mapping
`include/langc/analysis/borrow.h:13-24`; `src/analysis/borrow.cpp:243-250`, `:885-901`; `include/langc/mir/mir.h:120-132` (staged)
- **Spec:** `02` §6.3, §6.4 step 5, §7; M6 gate “outlives constraints” and “slice-coercion lifetime tests”.
- **Evidence:** `Loan` has no region field; there are no region variables, constraints or fixed point. `checkReturn` accepts only `static_loan` or an exact `ReturnLifetime::Parameter` id; calls do not consult callee signatures at the call site. `M6_IMPLEMENTATION.md:58-59` documents the call-lifetime limitation; `mut_call_alias` demonstrates the resulting unsoundness and `mut_call_return` a related false E0405. Tests contain no explicit/elided-lifetime or outlives fixtures.
- **Correction:** Implement region variables/constraints and a least-fixed-point solve; map call signatures to caller loans; enforce argument-outlives-result rules. If the owner intends a narrower conservative contract, that needs an explicit owner/spec decision, not just a documented limitation.
- **Acceptance:** A call result tied to a mutable parameter survives exactly as long as that parameter; escaping call results emit E0405; argument outlives checks are enforced; tests cover explicit/elided lifetimes and slice coercion regions.

### M4 — BoundsCheck operand validation is incomplete; uninitialized operands and invalid index types are accepted
`src/mir/mir.cpp:459-471`; `src/analysis/ownership.cpp:598-605`, `:399-401` (staged); `src/analysis/borrow.cpp:691-705`
- **Spec:** `02` §3.2 (reads require initialization), M6 gate “bounds-check MIR”; round-1 M1 acceptance.
- **Evidence:** Staged probe `bounds_uninit`: `verifyInitialization` accepts uninitialized base/index/length/proof, and `analyzeInitialization` returns **0 diagnostics** (staged `checkBlock` has no BoundsCheck case). Staged probe `bounds_ref_index` accepts a reference-typed index. `testBoundsCheckAccepted` uses uninitialized index/length and only runs borrow analysis; `testBoundsCheckVerifier` only tests a missing proof.
- **Correction:** In both the MIR verifier and initialization analysis, require source/index/length/proof initialization (or explicitly treat proof as metadata, see m5), reject reference-typed index/length, and validate the base is an array/fat reference. Decide whether proof is a local or verifier-only token.
- **Acceptance:** Uninitialized base/index/length/proof are rejected by the verifier and produce E0401 in analysis; a reference index is rejected; a fully initialized valid BoundsCheck passes; tests assert exact codes.

### M5 — Valid Static-root borrow is rejected by MIR verification
`src/mir/mir.cpp:451-458` (staged)
- **Spec:** `02` §2 (place roots include `Global`/`Static`), §6.2 (`'static` results), M6 gate valid static/input-reference return.
- **Evidence:** `verifyInitialization` requires `source_place.root == Local`. Staged probe `static_borrow_verify` throws `MIR borrow instruction is malformed`. `testStaticReferenceReturnAllowed` (`tests/unit/borrow_test.cpp:445-454`) borrows a static place but only calls `analyzeBorrowing`, bypassing the verifier.
- **Correction:** Accept `Global`/`Static` roots; apply the local range check only when the root is `Local`. Add a test that runs both `verifyInitialization` and `analyzeBorrowing`.
- **Acceptance:** A valid static borrow passes verification and analysis; a static reference return is accepted; an out-of-range local borrow still throws.

### M6 — Fat-reference pair preservation and slice-coercion lifetime obligations are not evidenced
`tests/unit/borrow_test.cpp:457-473`, `:578-586`; `src/analysis/borrow.cpp:751-758`; `include/langc/mir/mir.h:24-28`
- **Spec:** `02` §6.2 and §10 (pointer and length remain one carrier through assignment, branches, calls, return and `StorageDead`; slice coercion preserves the original loan/region); `01_LANGUAGE_SPEC.md:255-256, 541-542`; M6 gate.
- **Evidence:** `testSliceCoercionCarrier` only copies a fat local and asserts `carriers == 2`; `testCarrierCount` only counts locals. There is no branch/join, call, return or `StorageDead` pair-preservation test and no region/lifetime assertion. Coercion requires a whole-local array (`source_place.local` + `locals[...].array`), so a field/deref fixed-array place allowed by §5.2 is rejected. M9’s “logical pair retained” claim is not backed by the required tests.
- **Correction:** Represent and/or test the fat carrier as one logical pair across assignment, branch/phi, call argument/result, return and `StorageDead`; test loan/region preservation through slice coercion; either support fixed-array places through projections or document the narrowing with owner approval.
- **Acceptance:** The named pair-preservation and slice-region tests pass; the pair is never split; field/deref array coercion is either supported or explicitly scoped.

### M7 — Evidence/artifact mismatch and worktree drift: the recorded gate does not validate the reviewed diff
Repository state, `reports/m6/logs/*`, `build/debug`
- **Spec:** `AGENTS.md` milestone loop/evidence; M6 gate requires the exact current diff plus reproducible checks.
- **Evidence:** At review time `git status` shows `AM src/analysis/borrow.cpp`, `MM src/analysis/ownership.cpp`, `MM src/mir/mir.cpp` with 19 unstaged insertions / 4 deletions at 19:15-16; `M6.diff` and logs are 19:09. The user premise “worktree has no source changes outside staged diff” is false. `build/debug` artifacts are 18:58 and exhibit behavior absent from the staged tree: `bounds_uninit` yields 4×E0401 against `build/debug`, but **0 diagnostics** against an independently built staged tree. The logs/checks.tsv therefore cannot be tied to `M6.diff`; the 9-config/format/tidy/sanitizer claims are not reliable evidence for this diff.
- **Correction:** Freeze one tree: finish fixes, stage them, regenerate `M6.diff`/`diff.sha256`, rebuild every configuration from the exact staged/extracted tree, rerun the full gate, and update logs/reports. Do not edit the worktree during review.
- **Acceptance:** `git status` clean except the intentionally untracked `M6.diff`; digest matches; all logs are newer than final sources; a probe/binaries/source consistency check passes; full gate rerun.

---

## MINOR

### m1 — Reading through a mutable parent while a shared child is live is rejected E0407
`src/analysis/borrow.cpp:604-620`, `:634-640` (staged)
- **Spec:** `02` §5.5 (“temporarily suspends parent mutable access”), §5.4 (read through mutable reference allowed when not suspended by a child reborrow).
- **Evidence:** Probe `shared_child_parent_read`: `p=&mut x; c=&*p; read *p; use c` → E0407. The shared child suspends only mutable access; a read is compatible with a shared child.
- **Correction:** Make `hasConflictingChildForAccess` access-aware: a shared child blocks writes/moves/mutable borrows, not reads; retain E0407 for conflicting accesses.
- **Acceptance:** Read through the parent with a live shared child passes; write through the parent emits E0407/E0404; tests cover both.

### m2 — Diagnostic dedup by span/file masks distinct defects
`src/analysis/borrow.cpp:522-529`
- **Spec:** `02` §10 diagnostics/test obligations; round-1 m1.
- **Evidence:** `diagnose` suppresses any second diagnostic with the same span/file, even a different code/root cause. This can hide an E0404 alongside an E0407 at one instruction.
- **Correction:** Dedup only identical code+origin, or emit one primary diagnostic with secondary notes for the second defect.
- **Acceptance:** Distinct defects at one instruction are both visible (or one primary plus note); the same defect is reported once.

### m3 — `checkBorrowing` remains a production-facing API
`include/langc/analysis/borrow.h:45-47`; `src/analysis/borrow.cpp:966-972`
- **Spec:** M6 API/test boundary; round-1 m3.
- **Evidence:** The function copies the whole program and throws only the first message; no production caller exists after the driver switched to `analyzeBorrowing`.
- **Correction:** Remove it from the production header or clearly mark/relocate it as a test helper.
- **Acceptance:** No production declaration remains; tests use `analyzeBorrowing`; build stays green.

### m4 — Test exactness gaps hide the above defects
`tests/unit/borrow_test.cpp:519-536`, `:635-652`, `:855-899`
- **Spec:** `02` §10 required corpus; M6 gate; round-1 M8.
- **Evidence:** `testCallHoldsReference` writes `x` via `copyInst(x,y)` before the call, so its E0404 comes from the write, not from call-duration lending. `testBoundsCheckAccepted` uses uninitialized index/length and never runs initialization. There are no tests for parameter forwarding/moving, mutable call-result aliasing, disjoint-field child reborrows, static borrow through the verifier, or fat-pair branches/calls/returns/`StorageDead`.
- **Correction:** Add the missing positive/negative fixtures, assert exact codes/counts (and labels/spans where required), and ensure they fail on the staged code.
- **Acceptance:** Each defect above has a minimized test; tests pass only after the corresponding fix.

### m5 — Bounds proof is treated as a runtime local although it is verifier-only metadata
`src/mir/mir.cpp:465-469`; `include/langc/mir/mir.h` BoundsCheck comment; `03_IR_AND_OPTIMIZATION_SPEC.md:56,158,167`
- **Spec:** `03` defines `bounds.check`’s base-provenance token/proof as a verifier capability, not a runtime SSA value/operand.
- **Evidence:** The MIR verifier requires `bounds_proof < locals.size()`; the worktree adds an initialization read for it. A metadata proof id that is not a local cannot be represented, and an uninitialized proof local can produce E0401. `testBoundsCheckVerifier` uses `proof = 1` (an index local).
- **Correction:** Represent the proof as a separate verifier token/metadata id (or explicitly document a MIR-local placeholder and do not require initialization). Bind the token to exact base/index/length in the M8 verifier.
- **Acceptance:** A valid bounds check whose proof token is not a source local passes MIR validation; no E0401 is emitted for the proof; M8 proof identity is tested.

### m6 — Return/result reference-type consistency is not validated; borrow verifier flag checks are partial
`src/analysis/borrow.cpp:869-901`; `include/langc/mir/mir.h:127-132`; `src/mir/mir.cpp:451-458`
- **Spec:** `02` §5.2/§6.2 type-consistent carriers; round-1 m2.
- **Evidence:** `result_is_reference`, `result_mutable_reference`, and `result_fat_reference` are set but unused by `checkReturn`/the verifier; `testParameterReborrowReturnAllowed` returns a mutable child with `result_mutable_reference` defaulting false and passes. The MIR verifier does not check reborrow/deref, `slice_coercion`, or dest fat/reference consistency.
- **Correction:** Validate returned carrier kind/mutability/fatness against the declared result, and validate borrow/reborrow/slice flags and projections in `verifyInitialization`.
- **Acceptance:** Mismatched return/carrier and malformed borrow/reborrow/slice instructions are rejected; valid forms pass.

### m7 — Drop elaboration runs before borrow/NLL, contrary to the specified pass order
`src/driver/main.cpp:161-162`, `:194`; `src/analysis/ownership.cpp:770-781`, `:786-790`
- **Spec:** `02` §1 and §6.4 order: init/move → reference/loan dataflow → borrow/lifetime validation → drop elaboration.
- **Evidence:** `analyzeInitialization` performs `elaborateBlock` and `verifyDropCoverage`; the driver calls it before `analyzeBorrowing`. After borrow analysis, `checkDrops` only runs `verifyCopyOnly`, so the post-borrow drop-elaboration/verification step in §6.4 is not executed.
- **Correction:** Separate initialization analysis from drop elaboration; run borrow/NLL/escape checks first, then insert/verify drops. If the combined M5 pass is intentionally retained, document and test why the order is semantically equivalent.
- **Acceptance:** The driver follows the §6.4 order; drop/borrow interaction tests pass; no M5 scalar regression.

---

**Round-1 status:** C1, C2, C4, M2, M5 (init-before-borrow), M6, m1 and m4 are substantially addressed in the staged tree. C3/M3 remain unsound/incomplete for mutable call results and outlives; M1 remains incomplete; M4 is only partially fixed; M7 is correct for local borrows but broken for parameters; M8/M9 remain evidence gaps; C5 has no reference-MIR driver integration test. The unstaged worktree edits fix C2, M4’s initialization analysis, and M5’s static-root check, but they are not staged, not covered by the logs, and add no tests. A fresh round is required after staging a single coherent tree and rerunning the full gate.

**Review file not written:** the repository is read-only in this environment and the reviewer must not modify it; this result is returned inline.
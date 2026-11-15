I'll start by reading the project docs and reported evidence, then verify the diff identity and inspect the actual code.Now let me read the test suite and the ownership/MIR context.MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 5  MAJOR: 9  MINOR: 4
FINDINGS: C1–C5, M1–M9, m1–m4
EVIDENCE: `reports/m6/M6.diff`, `reports/m6/checks.tsv`, `reports/m6/test_counts.tsv`, `reports/m6/run_checks.out`, `reports/m6/logs/`; independently reproduced staged `gcc-debug` build/ctest (16/16) and targeted MIR probes.

**Note:** I could not save `/tmp/m6-review-round1.md`: `/tmp` is mounted read-only (`touch /tmp/_probe` → `Read-only file system`), and the repository is read-only. No repository files were modified or staged. The complete review follows inline.

## Diff identity

`reports/m6/M6.diff` SHA-256 is `806031ffce5418122447b5d78b5a733ed75911182578f860d43662a816d434d6`, matching `diff.sha256`. `diff -q` between `M6.diff` and `git diff --cached --binary` excluding `M6.diff`/`diff.sha256` exits 0. Identity passes.

However, the **working tree is not the reviewed diff**: `src/analysis/borrow.cpp`, `tests/unit/borrow_test.cpp`, `M6_IMPLEMENTATION.md`, and `REVIEW_REQUEST.md` have unstaged changes; the worktree has 36 borrow tests while `M6.diff` and the staged tree have 31, and the worktree report claims 33. `reports/m6/logs/borrow-tests.log` (mtime 17:38:14) predates the final source/test/binary edits (17:45:43–52). Findings below are against the exact reviewed diff.

## Checks performed

- Staged tree extracted and built with `gcc-debug`: success; `ctest` 16/16 passed (38.06 s); `langc_borrow_tests` exit 0.
- Targeted probes against staged `borrow.cpp`/`mir.cpp`/`ownership.cpp` (results cited below).
- Not rerun: the other 8 compiler/configuration combinations, `clang-format`, `clang-tidy`, sanitizer instrumentation, ELF checks, and the complete `run_checks.sh`; ctest directly in the repo is blocked because `build/debug/Testing` is read-only. The 9-config/56-check claims in `checks.tsv` are therefore unverified evidence, not independently reproduced.

## Critical findings

**C1 — Live shared/shared borrows are falsely rejected with E0404.**
`src/analysis/borrow.cpp:657-667`
Spec: `02_OWNERSHIP_AND_BORROW_CHECKER.md` §5.4 (“Shared/shared overlap is allowed”).
Evidence: probe `shared a=&x; shared b=&x; use a,b` returns `1 diagnostic E0404 "conflicting borrow while place is borrowed" @11`. The extra loop diagnoses every overlapping active loan without checking mutability/write access. `tests/unit/borrow_test.cpp:216 testSharedSharedAllowed` is vacuous: neither carrier is used, so both loans are dead before the second borrow.
Correction: remove the extra loop or restrict it to mutable loans/write accesses; make the conflict decision solely in `checkAccess`.
Acceptance: live shared/shared probe and a non-vacuous test return 0 diagnostics; mutable/mutable and shared/mutable still return E0404.

**C2 — Using a mutable reborrow through its child reference is rejected with E0404.**
`src/analysis/borrow.cpp:509-526`, `:555-567`
Spec: §5.4 (reading/writing through an active mutable reference is allowed), §5.5 (child suspension).
Evidence: probe `p=&mut x; child=&mut *p; read *child` returns `1 E0404 @12`. `throughMutable` allows only the child loan in `state[place.local]`, while `active` also contains the parent loan; the parent is not in `allowed`, so `overlap` produces E0404. This makes ordinary mutable reborrows unusable.
Correction: when accessing through a `DerefMutableRef`, allow the child loan and its active ancestor chain, excluding only loans suspended by that child.
Acceptance: reading and writing `*child` produce 0 E0404; accessing the suspended parent directly still produces E0407.

**C3 — Call results and untracked returned references escape with no diagnostic.**
`src/analysis/borrow.cpp:175-185`, `:719-726`, `:773-776`
Spec: §6.2 (call results inherit the input loan set), §6.3 (returned reference must derive from a parameter or `'static`), §7.
Evidence: `r=&x; call f(r)->s; StorageDead x; use s` returns `0 diagnostics`; a reference-returning function returning a never-borrowed local reference also returns `0 diagnostics`. `Call` falls through the transfer `default` and clears dest, ignoring arguments; `checkReturn` returns early when the carrier has no loan state. This is an unsound acceptance, not just a precision issue.
Correction: implement call-signature lifetime mapping/loan propagation; treat an untracked reference return as E0405; reject references with no static/parameter derivation.
Acceptance: both probes emit E0405; valid parameter/static returns remain accepted; a call result tied to a live parameter is accepted.

**C4 — Writing through a shared reference is silently accepted.**
`src/analysis/borrow.cpp:690-698`, `:292-310`
Spec: §5.4 (a write conflicts with every overlapping live loan).
Evidence: `r=&x; move y -> *r; use r` returns `0 diagnostics`. `Move` checks the destination only when `!isReferenceLocal(inst.dest_place.local)`, so a deref destination rooted at reference `r` is skipped; `uses` also omits `dest_place.local`, so the loan can be inactive at its own write.
Correction: apply the write conflict check for `dest_place` whenever it contains a deref, regardless of the destination local’s reference flag; include `dest_place.local` in `uses`.
Acceptance: writing through a shared reference emits E0404; writing through an active mutable reborrow is allowed; test both.

**C5 — A clean M6 reference program reaches `checkDrops` and becomes an internal error.**
`src/driver/main.cpp:191-195`, `src/analysis/ownership.cpp:701-720`
Spec: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` M6 gate (driver/ownership/SSA integration).
Evidence: probe with `x: i32; r=&x; return` gives `analyzeBorrowing` 0 diagnostics, `analyzeInitialization` 0 diagnostics, then `checkDrops` throws `std::runtime_error("unsupported ownership construct in M4")`. `verifyCopyOnly` rejects BorrowShared/BorrowMutable, Move, StorageDead, Drop, BoundsCheck, and non-I32/Bool locals; the driver catches it as `internal_error`. There is no successful end-to-end M6 path for a reference-bearing program.
Correction: give the M6 boundary its own drop/ownership validation, or skip the Copy-only boundary for M6 constructs; add a driver integration test using valid reference MIR.
Acceptance: the clean program returns normally (or reaches the documented M8 SSA boundary), never `internal_error`; M1–M5 scalar behavior remains unchanged.

## Major findings

**M1 — BoundsCheck operand validation is incomplete.**
`src/mir/mir.cpp:451-459`; `src/analysis/ownership.cpp:552-620`
Spec: 08 M6 gate (“bounds-check MIR”); implementation report claims operands are validated.
Evidence: `BoundsCheck` with base local 999 (out of range) is accepted by `verifyInitialization`; only `kNoValue` is checked, and `require()` does not validate range/initialization/type. `validateFunction` has no BoundsCheck case.
Correction: validate base/index/length local IDs, initialization, scalar/array types, and proof ID; reject malformed MIR.
Acceptance: base 999, uninitialized base, and invalid index/length throw; valid BoundsCheck passes.

**M2 — Reborrows are not validated as dereferences of the parent.**
`src/analysis/borrow.cpp:616-628`
Spec: §5.5 (“Reborrow parent-child relationships must be explicit in MIR and verified”).
Evidence: `reborrow=true` with `source_place = local(parent)` and no Deref projection returns 0 diagnostics. The code only checks that the source is a reference with a live carrier.
Correction: require the source projection sequence to begin with `DerefSharedRef`/`DerefMutableRef` matching the requested mutability.
Acceptance: a no-deref reborrow emits E0407; `&*p`/`&mut *p` still pass.

**M3 — The region/outlives fixed point required by §6.3/§6.4 is absent.**
`include/langc/analysis/borrow.h:13-24`; `src/analysis/borrow.cpp:765-793`
Spec: §6.3, §6.4 step 5, §7.
Evidence: `Loan` has no region/outlives field; only `parameter_loan`, `static_loan`, and `parameter` exist. Call results cannot inherit a callee lifetime; `M6_IMPLEMENTATION.md:52-53` explicitly admits “a callee result lifetime cannot be mapped to a caller loan.” That is a required M6 behavior, not a permissible limitation.
Correction: add region variables/constraints and a fixed point over calls/returns/branches; map signature lifetimes to caller loans.
Acceptance: call results tied to a parameter survive exactly as long as that parameter; escaping call results emit E0405; tests cover both.

**M4 — Reborrow child loans lose field/index projections, causing false conflicts.**
`src/analysis/borrow.cpp:85-104`
Spec: §5.3 (place overlap), §5.5 (reborrow precision).
Evidence: parent `&mut x`; child reborrow of `(*p).f0`; second mutable borrow of `(*p).f1` returns `4 diagnostics: E0407@12, E0404@12, E0404@13, E0404@14`. `childLoan` uses `parent_loan.place`, so the child loan covers the whole parent place instead of the reborrowed projection.
Correction: compose the parent place with the reborrow projections when creating the child loan.
Acceptance: disjoint-field reborrows produce no conflict; overlapping-field reborrows still produce E0404; same-span duplicate diagnostics are eliminated.

**M5 — Borrow analysis runs before definite-initialization analysis.**
`src/driver/main.cpp:160-178`
Spec: §6.4 step order (initialization before borrow checking).
Evidence: `analyzeBorrowing` is called at line 161 and returns early on its diagnostics; `analyzeInitialization` is only called at line 177. Borrow diagnostics can mask E0402 initialization diagnostics, and the pipeline does not implement the specified ordering.
Correction: run `analyzeInitialization` first, merge/order diagnostics, then borrow analysis.
Acceptance: a program with both an initialization error and a borrow error reports the initialization error (or both in the specified order), not only the borrow error.

**M6 — Mutable-reference `Copy` uses E0404 instead of E0406.**
`src/analysis/borrow.cpp:671-677`
Spec: §10 diagnostic code assignment (invalid Copy/Drop is E0406).
Evidence: probe returns `E0404 "mutable reference cannot be copied; move or reborrow it"`; the string `E0406` does not occur in `src/`, and `testMutableReferenceCannotBeCopied` asserts the wrong code.
Correction: emit E0406 for the invalid Copy (and any invalid Drop), retaining E0404 for loan conflicts.
Acceptance: mutable-reference Copy and invalid Drop tests assert E0406; E0404 conflict tests unchanged.

**M7 — Call arguments do not consume exclusive references or participate in outlives checking.**
`src/analysis/borrow.cpp:719-726`, `:175-185`
Spec: §6.2, §6.3, §7.
Evidence: `checkInstruction` reads every call argument with access `"read"`; transfer `default` ignores all arguments and only clears the call destination. A mutable reference passed by value remains usable after the call, and no argument lifetime/outlives constraint is generated.
Correction: move/consume exclusive reference arguments in the transfer function and add argument-to-parameter lifetime constraints.
Acceptance: using a mutable reference after passing it by value emits E0404/E0405; a shared reference remains copyable; tests cover both.

**M8 — Test coverage and evidence do not support the M6 gate.**
`tests/unit/borrow_test.cpp:216`, `:291`, `:334`, `:570`, `:652`, `:705`; `reports/m6/logs/borrow-tests.log:1`
Spec: 08 M6 gate (full corpus: branch/loop NLL, escaping-reference rejection, disjoint-field loans, fat-pair preservation, slice-coercion lifetime tests); §10 required diagnostics.
Evidence: `testSharedSharedAllowed` has no carrier uses; `testDisjointFieldsAllowed` and `testConstantIndicesDisjoint` let the first loan die before the second borrow; `testCarrierCount` asserts only `carriers == 2`; `testBoundsCheckVerifier` covers only a valid case and a missing proof; `testSecondLiveReborrowRejected` copies a mutable reference (extra E0404) but asserts only E0407. There are no tests for live shared/shared, mutable-child dereference, write-through-shared, call-result escape, uninitialized reference return, field-precise reborrow, fat pair through branches/calls/return/StorageDead, slice-coercion lifetime, call outlives, or BoundsCheck operand range. `borrow-tests.log` contains only the command line and predates the source; `M6.diff` has 31 tests while the worktree has 36 and the worktree report claims 33.
Correction: add the missing positive/negative cases, assert exact diagnostic codes/counts, regenerate logs after the final source, and stage the reviewed tree.
Acceptance: each named scenario has a test; exact counts match; logs are newer than sources and match `M6.diff`; the worktree matches the reviewed diff.

**M9 — Fat-reference pair preservation is not represented or tested.**
`include/langc/mir/mir.h:14-28`; `reports/m6/M6_IMPLEMENTATION.md:54`
Spec: 08 M6 gate (“fat-reference pair preservation”); M6 scope (thin/fat reference carriers and slice coercions).
Evidence: `MirLocal` carries only `fat_reference` and `array_length` booleans/values; there is no data-pointer/length pair in the carrier model. The report explicitly defers “physical two-word layout” to M8, and `testCarrierCount` only checks thin carriers.
Correction: represent the fat carrier as a logical pair and test its preservation through assignments, branches, calls, returns, and StorageDead; alternatively obtain an owner scope decision if physical layout is intentionally M8.
Acceptance: pair preservation tests pass across those control-flow/ABI edges; the M6 report and gate evidence agree.

## Minor findings

**m1 — Different diagnostics duplicate on the same instruction.**
`src/analysis/borrow.cpp:485-493`
Spec: §10 diagnostic contract; review request requires duplicate diagnostics not to mask distinct defects.
Evidence: the field-reborrow probe emits both E0407 and E0404 on the same span. `diagnose` dedups only identical code+span+file, so distinct root causes produce multiple errors at one instruction.
Correction: deduplicate by instruction/origin or emit one primary diagnostic with notes for the second defect.
Acceptance: the probe returns one diagnostic per instruction; distinct instructions still produce distinct errors.

**m2 — Borrow instructions are not validated by the MIR verifier.**
`src/mir/mir.cpp:461-468`
Spec: MIR verification/M6 gate.
Evidence: BorrowShared/BorrowMutable fall into the generic `arguments` branch; source/dest places, projections, reference/fat flags, and reborrow/slice flags are not checked.
Correction: add an explicit Borrow case validating source root/projections, destination type/flags, reborrow and slice-coercion consistency.
Acceptance: malformed borrow instructions throw; valid borrows pass.

**m3 — `checkBorrowing` remains a production-facing copy/throw API used only by tests.**
`include/langc/analysis/borrow.h:47`; `include/langc/analysis/ownership.h:40`; `src/analysis/borrow.cpp:858-864`
Spec: M6 API/ownership boundary.
Evidence: it copies the whole `MirProgram` and throws only the first message; no production caller exists after the driver switched to `analyzeBorrowing`. The ownership header still declares it.
Correction: remove it from the production headers or clearly mark/relocate it as a test helper.
Acceptance: no production declaration remains; tests use `analyzeBorrowing`/`checkDrops` directly; build stays green.

**m4 — `testSecondLiveReborrowRejected` copies a mutable reference and hides an extra diagnostic.**
`tests/unit/borrow_test.cpp:705-724`
Spec: §10; test exactness.
Evidence: after the expected E0407, `copyInst(use_child, child)` copies a mutable reference, which also emits E0404; the test asserts only `countCode(..., "E0407") == 1`, so it passes despite the unintended second defect.
Correction: use a move (or a shared carrier) for the final use, and assert total diagnostics.
Acceptance: the test produces exactly the intended E0407 and no E0404.

## Scope/owner status

No owner blocker: the defects are ordinary implementation and evidence failures. M6 was explicitly authorized by owner message `m01202`; the missing outlives/fat-pair work is an in-scope gate failure, not a scope change.
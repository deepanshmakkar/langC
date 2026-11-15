I'll start by orienting myself in the repository and the evidence.MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 2  MINOR: 1
FINDINGS: M6-R8-1, M6-R8-2, M6-R8-3, M6-R8-4, M6-R8-5
EVIDENCE: reports/m6/{M6.diff,diff.sha256,checks.tsv,test_counts.tsv,run_checks.out,logs/}; independent probes in /tmp/agents/m6r8/probe/ (reviewer scratch; no repo files touched)

## Verified first (so findings are not confused with regressions)

- **Diff identity**: `git diff --cached -- . ':(exclude)reports/m6/M6.diff' ':(exclude)reports/m6/diff.sha256'` = `2f79e594c2c906a43b9c8e9f2dc9f9f1b6e018f074f961ccafffa22278d6e2fd`, matching `reports/m6/M6.diff` and `reports/m6/diff.sha256`; base `e7b860d776a4`; no unstaged/untracked changes; 93 staged files; no spec/SCOPE/AGENTS changes.
- **Gates**: `reports/m6/checks.tsv` 62/62 PASS (only expected unknown-command rc=2), 62 logs, `run_checks.out` 0 failures; `test_counts.tsv` 9 configurations × 16 tests, each 100% passed; evidence mtimes (06:55) are after the sources (06:38). Independently reran debug: `ctest --preset debug` 16/16, including M1–M5 suites (`m2_golden`, sema/ssa/ownership, `m4_e2e`, `m4_differential`, `bridge_contract`, help/version). I inspected the other 8 configurations' logs rather than rebuilding them.
- **79 borrow tests**: 79 definitions and 79 `main` calls in `tests/unit/borrow_test.cpp`; pristine binary rc=0.
- **R7-3 fixed**: disabling the closure loop at `src/analysis/borrow.cpp:1151-1152` (`while (changed)` → `while (changed && false)`) makes the suite abort at `tests/unit/borrow_test.cpp:1487: Assertion 'transitive' failed`; normal build passes. `chain_loan` handling is correct.
- **R7-1 acceptance probes pass**: `a=&x; y=a; b=&y; StorageDead(x); out=**b` → exactly `E0405@23`; `c=*b` and control `c=y` also → `E0405@23`.
- **R7-2 intended case passes**: live `&mut` with `Branch(condition=b)` → exactly one `E0404`; unborrowed control → 0.

## Findings

### M6-R8-1 — CRITICAL — R7-1 remains an unsound acceptance: a reload through a reference is not a use of the pointee storage
- **Location**: `src/analysis/borrow.cpp:452-476` (`uses`), `:492-503` (`terminatorUses`), `:505-548` (`solveLiveness`), `:987-997` (StorageDead E0405 keys on `active`), `:224-236` (deref load), `:551-585` (`activeLoans`).
- **Defect**: `*b = &x` (where `b: &mut &T`, `y` is the reference-valued storage) correctly updates `state[y]`, but `y` is never in the liveness `uses` of the load `c = *b`, because `uses()` adds only the pointer local `b`, not the pointee storage `y`. Consequently the stored loan over `x` is never in `active` at `StorageDead(x)`, and the E0405 check never fires. The R7-1 correction explicitly required "liveness must treat a dereference of a reference-to-reference as a use of the pointee storage"; that was not implemented.
- **Evidence**: `/tmp/agents/m6r8/probe/p_store.cpp` `store_reload` (`a=&x; y=&w; b=&mut y; *b=a; StorageDead(x); c=*b; out=*c`) → **0 diagnostics**, silent use-after-free. `store_copyonly` also 0.
- **Spec**: 02 §6.2 line 206 ("Uses include dereference … through the reference. The loan is active where at least one live carrier's propagated set contains it"), §6.2 line 192 (storage/reload atomic ownership event), §5.2 line 143, §10 ("every discovered unsound acceptance becomes a blocker and a minimized regression test"), 01 §8.3 (reference-valued locals/`&mut &T` are representable).
- **Correction**: treat a deref of a reference-to-reference as a use of the reference-typed storage reachable through the pointer (add those locals to `uses`/`terminatorUses`, or strong-update the pointer carrier with the stored set and keep that set live). If this cannot be modeled, reject.
- **Acceptance**: `p_store` `store_reload` yields exactly one `E0405` at `StorageDead(x,23)`; a minimized regression test of the same shape fails when the use rule is removed; no new diagnostics on the 79-test suite and 62 checks.

### M6-R8-2 — CRITICAL — Move through a projected deref destination never updates the stored reference
- **Location**: `src/analysis/borrow.cpp:240-262` (`Move` branch: `!dest_place.projections.empty()` → mark source moved and return, with no `state[dest_place.local]` update).
- **Defect**: `*b = move r` leaves the storage `y` with its stale/no loan set. Copy has the projected-store fix (`:203-212`), Move does not. A later load through `b` returns the wrong provenance, so a dangling mutable reference is accepted.
- **Evidence**: `/tmp/agents/m6r8/probe/p_move.cpp` both probes → 0 diagnostics; `/tmp/agents/m6r8/probe/p_store2.cpp` `move-store + direct y read` → 0, while the identical copy-store control → `E0405@23`. The direct-y control proves this is a Move-path defect, not only the liveness issue of R8-1.
- **Spec**: same as R8-1 (02 §5.2/§6.2 atomic carrier assignment and move; §10 blocker rule).
- **Correction**: perform the same strong update of reference-valued storage for a Move whose destination is a deref of a reference local (`state[pointee] = state[source]`), and mark the source moved. If unmodelable, diagnose rather than ignore.
- **Acceptance**: `p_move` reload and direct-read variants each yield exactly one `E0405` at `StorageDead(x,23)`; add Move-variant minimized tests; 79-test suite and 62 checks remain green.

### M6-R8-3 — MAJOR — `testProjectedStorePropagatesReferenceLoans` is vacuous (mutation-check evidence gap)
- **Location**: `tests/unit/borrow_test.cpp:1801-1819`; the masking read is `copyInst(out, a)` at `:1816` after `StorageDead(x)`.
- **Defect**: keeping `a` live across `StorageDead(x)` yields E0405 from `a`'s carrier regardless of the store. Disabling the projected-store branch at `src/analysis/borrow.cpp:203` (guard → `if (false && …)`) leaves the whole 79-test suite green, while the same program with `c = *b` changes from `E0405@23` to 0. The test therefore provides no regression protection for the very code it names.
- **Spec**: 02 §10 ("Every discovered unsound acceptance becomes a blocker and a minimized regression test"), 08 M6 gate corpus evidence.
- **Correction**: make the test observe the stored carrier — reload through `b` (`c=*b; out=*c`) and/or read `y` directly after the store — and add a Move variant.
- **Acceptance**: the test fails with the `:203` branch disabled and passes on current source.

### M6-R8-4 — MAJOR — R7-2 fix over-rejects valid NLL: `checkTerminator` ignores liveness
- **Location**: `src/analysis/borrow.cpp:1181-1205` (builds `active` from every carrier in post-block `state`); compare `activeLoans()` at `:551-585`, which does filter by `live_before`.
- **Defect**: a mutable loan whose last use precedes the branch is still carried in `state` and is treated as live. `r=&mut x; *r=…; if x {}` now emits `E0404` at the terminator, although the loan is dead under NLL and the direct read is legal. This is a regression introduced by the R7-2 fix (pre-fix code did not check the terminator at all).
- **Evidence**: `/tmp/agents/m6r8/probe/p_term.cpp` `last-use-before-branch` → `E0404@60` (expected 0); live case and unborrowed control behave correctly.
- **Spec**: 02 §6.2 line 206 (loan active only while a live carrier holds it), §5.4 line 168 (only a **live** mutable loan rejects a direct read), 02 §10 (false positives in intended supported patterns need a minimized test and refinement).
- **Correction**: filter the terminator's carriers by liveness (block live-out plus `terminatorUses`), mirroring `activeLoans`.
- **Acceptance**: the last-use-before-branch probe returns 0; `testBranchConditionReadConflicts` still returns exactly one E0404; add a mutable-loan last-use-before-branch regression test.

### M6-R8-5 — MINOR — Round-7 fix report overstates what was implemented
- **Location**: `reports/m6/FIXES_ROUND_7.md:8` ("A projected store through a reference updates the stored reference state") and `:10` ("conflict checking against live mutable loans"), with `reports/m6/M6_IMPLEMENTATION.md` limitations.
- **Defect**: the projected store is only handled for Copy (not Move, see R8-2) and its test is vacuous (R8-3); the terminator check is not liveness-filtered (R8-4).
- **Spec**: 08 gate evidence/report accuracy; 02 §10.
- **Correction**: after fixing R8-1/R8-2/R8-4, restate the claims to match behavior and cite mutation-checked tests.
- **Acceptance**: report wording matches the code paths and the new tests fail when those paths are disabled.

## Non-blocking observations
- `argument_loans` in the Call transfer remains dead; region-based E0405 at `src/analysis/borrow.cpp:1174` is still effectively unreachable. Neither blocks M6, but both should be recorded rather than implied as active checks.
- The R7-2 E0404 is emitted at the terminator span, not the condition sub-expression; the diagnostics spec does not require otherwise.

I did not edit or stage any repository file; all builds, patches and probes were confined to `/tmp/agents/m6r8`. I did not rebuild the other eight ctest configurations — I verified their recorded 16/16 summaries and freshness, and independently reran debug.

*Skipped: full 9-configuration rebuild and clang-tidy/format re-run in scratch; both were covered by inspected logs. Risk: a stale-but-timestamped log could hide a configuration-specific failure, though the debug rerun plus the 79-test suite and hash-identical tree make that unlikely.*
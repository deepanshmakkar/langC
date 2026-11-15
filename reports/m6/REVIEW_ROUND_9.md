I'll start by orienting myself in the repository and the evidence.**MILESTONE: M6**
**VERDICT: NEEDS_CHANGES**
**CRITICAL: 1  MAJOR: 0  MINOR: 2**
**FINDINGS:** M6-R9-1 (`src/analysis/borrow.cpp:982-986, :995-997, :1020-1022, :913-969`), M6-R9-2 (`src/analysis/borrow.cpp:466-481`), M6-R9-3 (`reports/m6/M6_IMPLEMENTATION.md:15-16`)
**EVIDENCE:** `reports/m6/{checks.tsv,run_checks.out,logs/}`, `reports/m6/FIXES_ROUND_8.md`, `/tmp/agents/m6rev8/{tree,probe2,wtree}`

## Independent re-verification of round 8
- **R8-1 FIXED** — probe `store_reload`/`store_move`/`store_copyonly` → one `E0405@23` (was 0). Disabling the pointee-use rule aborts `tests/unit/borrow_test.cpp:1761` (`countCode(...) == 1`).
- **R8-2 FIXED** — projected `Move` dest updates the stored reference (`E0405@23`; direct variant includes a plausible `E0404@26`). Disabling the branch aborts `tests/unit/borrow_test.cpp:1829`.
- **R8-3 FIXED** — Copy-store branch mutation aborts `tests/unit/borrow_test.cpp:1761` (rc=134); Move variant exists (independent tree `/tmp/agents/m6rev8/mut1`).
- **R8-4 FIXED** — last-use-before-branch case now 0 diagnostics; removing `block_live_out` filter aborts `tests/unit/borrow_test.cpp:1865`.
- **R8-5 FIXED** for the round-7 errors; the new claims in `M6_IMPLEMENTATION.md` are still one overstatement (M6-R9-3).

## Gate evidence (independently confirmed)
- **Diff identity:** `sha256sum reports/m6/M6.diff` = `0277dd97…`; `git diff --cached -- exclude M6.diff/diff.sha256 | sha256sum` = same. Tree = 87 A + 8 M, 95 files, +6358/-22, nothing unstaged; I did not modify or stage anything.
- **62/62 checks** PASS in `reports/m6/checks.tsv` (`run_checks.out`: `M6 checks: 0 failure(s)`); only expected non-zero is `unknown-command` 2/2.
- **9 configs × 16 ctest** — all 10 ctest logs say `100% tests passed, 0 tests failed out of 16`; my own out-of-tree build (`/tmp/agents/m6rev8/tree`) reproduces `16/16`, `langc_borrow_tests` rc=0.
- **80 borrow tests** — 80 `void test` defs and 80 calls; suite is assert-only so log bodies are empty; count verified from source/diff, not from logs.
- **Freshness caveat (not a finding):** `run_checks.sh` ends with `sed -i 's/[[:space:]]*$//'` over all logs, so mtimes (~08:34:28) don't evidence per-check execution order; content is consistent with the frozen diff.
- **M1–M5 regressions:** sema/ssa/ownership/m2/m3/m4/bridge/help/version all pass in ctest; spec tree untouched; `src/ssa/ssa.cpp:146-153` cleanly rejects M6 instructions until M8.

## Findings

**M6-R9-1 (CRITICAL, missed mandatory conflict) — writes into a whole reference carrier are never conflict-checked.**
`src/analysis/borrow.cpp:982-986` checks a Copy destination only `if (…!inst.dest_place.projections.empty()) … else if (inst.dest != kNoValue && !isReferenceLocal(inst.dest))`; `:995-997` (Move) requires `!isReferenceLocal(dest_place.local) || !projections.empty()`; `:1020-1022` (Call) and the Borrow dest path `:913-969` never call `checkAccess(dest,"write")` for reference dests. So `y = r`, `y = move r`, `d = &w`, `d = call()` while a live loan's place is `y`/`d` produce **0 diagnostics**.
*Spec:* `02_OWNERSHIP_AND_BORROW_CHECKER.md` §5.4 — “A write, move, mutable borrow or drop of a place conflicts with every overlapping live loan.” §10 — E0404 “conflicting shared/mutable borrow, write, move or drop”; “Every discovered unsound acceptance becomes a blocker and a minimized regression test.”
*Evidence (probes `/tmp/agents/m6rev8/probe2`):* `W1' copy into borrowed carrier, legal read through q: (0)`, `W2' move into mutably-borrowed carrier: (0)`, `W3 shared-borrowed carrier overwritten: (0)`, `X1 borrow into mutably-borrowed carrier: (0)`, `X2 call result into mutably-borrowed carrier: (0)`; NLL control `X4 write after q last use: (0)` is correctly silent. Mitigation: `StorageDead` E0405 (`:1005-1016`, incl. parent closure) still backstops dangling reads (`R1`/`R2` probes), so this is an aliasing-rule acceptance, not a demonstrated memory-safety escape.
*Correction:* run `checkAccess(..., "write", …)` for reference destinations in Borrow, Copy, Move and Call (keep the E0406 Copy-of-mutable-ref rule first), exactly as for non-reference dests. Mutation-tested in `/tmp/agents/m6rev8/wtree`: patched Copy+Move check yields `E0404@13` on `W1'`/`W2'` while the full 80-test suite stays green (rc=0) — the guard is not load-bearing.
*Acceptance:* minimized tests for Copy, Move, Borrow and Call dest writes into a carrier with a live mutable loan (one E0404 each; shared-loan variant per §5.4), NLL control = 0, and rerun of 62 checks + 9×16 ctest and the 80-test suite.

**M6-R9-2 (MINOR, false positive) — R8-1 pointee-use rule keeps a stale carrier live.**
`src/analysis/borrow.cpp:466-481` adds the pointee local as a use for every deref of the source place, regardless of whether the carrier still stores that loan at that point. Probe `F1'` (`y=&x; r=&mut y; r=&mut v; StorageDead(x); c=*r; out=*c`) → `E0405@13 (reference outlives referent storage)`, while control `F1c` (no deref of `r`) → 0. `y` is dead; the rejection is wrong but conservative. *Spec:* §6.2 active-loan definition (“at least one live carrier’s propagated set contains it”) and §10 (“Every false positive in an intended supported pattern receives a minimized conformance test and a documented checker refinement”).
*Correction:* gate the pointee-use add on the forward state at the use site (carrier still holds the loan), or document the over-approximation explicitly in the limitations list. *Acceptance:* retargeted-carrier scenario → 0 diagnostics plus a documented refinement/limitation; suite and checks unchanged.

**M6-R9-3 (MINOR, report accuracy) — overstatement plus undisclosed limitation.**
`reports/m6/M6_IMPLEMENTATION.md:15-16` says “mutable borrow, write, move, drop and shared borrow against a mutable loan conflict”, and the limitations list (`:56-78`) does not disclose either the reference-carrier write skip or the R8-1 over-approximation. *Correction:* restate after fixing R9-1 and add the R9-2 limitation line. *Acceptance:* statements match probes.

Carried-over non-blocking notes (unchanged, still true): `argument_loans` collected but unused in the Call transfer; the region-constraint `E0405` path at `src/analysis/borrow.cpp:1174` is effectively unreachable; branch `E0404` is labeled at the terminator span rather than the condition expression.

Skipped: frontend cannot express references/arrays/structs (synthetic-MIR only), so no source-level end-to-end borrow programs were exercised; BoundsCheck dominance is an SSA/IR obligation (`03_IR_AND_OPTIMIZATION_SPEC.md:167`) deferred to M8. Risk if shipped as-is: M6 accepts reassignment of a live-borrowed reference carrier — an aliasing-rule hole matching the round-8 class, so it should not be accepted until R9-1 is fixed with tests.
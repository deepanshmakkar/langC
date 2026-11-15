I'll start by orienting in the repository and reading the key evidence files.Diff identity confirmed (staged diff excluding the two report files = `bf1099…`, matches both `M6.diff` and `diff.sha256`). Now the round-5 findings and fixes.MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 3  MINOR: 2
FINDINGS: F1–F6
EVIDENCE: `/home/debianuser/projects/compiler/reports/m6/` (`M6.diff`, `diff.sha256`, `checks.tsv`, `test_counts.tsv`, `logs/`, `REVIEW_ROUND_4.md`, `REVIEW_REQUEST.md`); direct probes in this session.

## Findings

### F1 — CRITICAL: call result at a join keeps only one possible referent loan
- **file:line:** `src/analysis/borrow.cpp:217-225`, `:251-255`; call-loan creation `:72-99`.
- **Spec:** 02 §5.2 (carrier sets/call results), §6.2 (call result receives input loan set), §5.4 (conflict rules).
- **Evidence:** Branch `r=&x` / `r=&y`; `call identity(r) -> res`; read `*res`; write `y` while `res` live → **0 diagnostics, E0404=0**. Same setup with `StorageDead(y)` while `res` live → **0 diagnostics, E0405=0**. The result carrier is replaced with one fresh call loan whose place is copied from only the first argument loan (`referent_loan = *state[argument].begin()`).
- **Correction:** Represent the call result with the full argument loan set (one call loan per possible argument loan, or preserve all loans in `state[dest]`), and attach region/metadata per loan instead of overwriting the result place with the first referent.
- **Acceptance:** The two probes above must report E0404 at the `y` write and E0405 at `StorageDead(y)`; add both as regression tests.

### F2 — MAJOR: valid parameter/static-derived call results are rejected
- **file:line:** `src/analysis/borrow.cpp:239-255`; `checkReturn` `:1003-1017`; `precreateLoans` `:72-99`.
- **Spec:** 02 §6.3 (returned reference tied to parameter/static), §7 (signature lifetimes); 01 §8.3.
- **Evidence:** `call identity(param) -> res; return res` with `return_lifetime=Parameter` → **E0405 @90 “returned reference escapes its referent region”**. Same with a reference derived from a static and `return_lifetime=Static` → **E0405 @90**. The call loan never inherits `parameter_loan`, `parameter`, or `static_loan`, so `checkReturn` cannot recognize the valid tie.
- **Correction:** Propagate parameter/static provenance from the argument loan to the call loan (for a single-argument identity, exactly; otherwise model the signature or conservatively accept only when every possible result loan is parameter/static-tied).
- **Acceptance:** Both probes yield zero E0405; add parameter and static call-result return tests.

### F3 — MAJOR: `Copy` through a projected destination corrupts the reference value’s carrier
- **file:line:** `src/analysis/borrow.cpp:176-186`.
- **Spec:** 02 §5.2 (carrier propagation), §3.2 (`StorageDead` legality), §5.4.
- **Evidence:** `a=&x` shared, `b=&y` mutable; `Copy` with value `a`, `dest_place=deref(b)`; `StorageDead(x)`; use `a` → **0 diagnostics, loans=2; expected E0405 at `StorageDead(x)`**. `transfer` sees `inst.dest == a` (the copied reference value) and executes `state[a].clear()`, destroying the live loan over `x`; the actual destination place is projected (`deref(b)`).
- **Correction:** Determine the destination from `dest_place`. Only replace carrier state when the destination is the whole local; when `dest_place` is projected, do not touch `state[inst.dest]`. Propagate the copied reference’s loans from `lhs`/source only for whole-reference destinations.
- **Acceptance:** The probe reports exactly one E0405 at `StorageDead(x)`; `a` still carries its loan after the write; add as a regression test.

### F4 — MAJOR: `transfer` mutates `report.constraints`/`outlives` on every fixpoint visit
- **file:line:** `src/analysis/borrow.cpp:243-247` (side effects), `:339-347` (unconditional second pass), loop at `:305-337`.
- **Spec:** 02 §6.2/§6.3 (fixed-point solving, deterministic report), M6 gate evidence quality.
- **Evidence:** A straight-line three-call function produces `outlives` = 8 entries with each direct pair duplicated; the two-hop closure probe produces 5 entries. `transfer` runs once per worklist visit plus once in the final pass, so call constraints/outlives are appended repeatedly; loop iterations grow the report further. Evidence such as `!outlives.empty()` is therefore weak.
- **Correction:** Make `transfer` pure. Accumulate call constraints/outlives in a separate context during the final pass, or deduplicate and rebuild them once after convergence.
- **Acceptance:** A three-call straight-line report contains exactly the three direct pairs plus the two composed pairs, with no duplicates; a loop function’s `constraints`/`outlives` counts are stable and equal across repeated analysis.

### F5 — MINOR: outlives composition is not a true transitive fixed point
- **file:line:** `src/analysis/borrow.cpp:1078-1105`.
- **Spec:** 02 §6.3 (“solve to least fixed point”); R5’s fixed-point claim.
- **Evidence:** Three-hop chain `a→r1→r2→r3` prints `has_3_to_0=0`, E0405=0. The composition loop composes only `report.constraints`; derived pairs are added to `function_outlives`/`outlives` but never fed back as candidates. A four-hop chain therefore lacks `(3,0)`. The required depth-2 `testRegionOutlivesClosure` does pass, and a composition-disabled build (`while (changed)` → `while (false)`) produced `has_2_to_0=0`, so that test would fail as R5 required.
- **Correction:** Compose over the growing `function_outlives` relation (or an adjacency closure), not only the original constraint list; alternatively document and test that omitted pairs are redundant because region inclusion is transitive.
- **Acceptance:** The three-hop probe contains `(3,0)` (or the limitation is explicitly documented and tested); composition-disabled build still fails `testRegionOutlivesClosure`.

### F6 — MINOR: `Move` from a dereferenced place marks the reference itself moved
- **file:line:** `src/analysis/borrow.cpp:188-196`.
- **Spec:** 02 §4 (move semantics), §5.2 (MIR reference-use categories), §10 E0402.
- **Evidence:** `r=&mut x`; `Move` from `deref(r)` to a value local; then read `*r` → **E0402 @40 “use of moved reference”**. Moving/copying the referent must not move the reference carrier. (A non-Copy move out of `*r` should instead be rejected at the move site, not poison `r`.)
- **Correction:** Mark a reference moved only when the move source is the whole reference local with no dereference; for projected moves, reject move-out-of-deref at the instruction or treat it as a read.
- **Acceptance:** The probe yields no E0402 after the projected move, or exactly one diagnostic at the move site; add a regression test.

## Round-5 items R1–R10

| Item | Result | Evidence |
|---|---|---|
| R1 slice coercion/loan/conflict | **PASS** | `src/mir/mir.cpp:466-474` rejects projected/static sources; `testSliceProjectionCoercion`, `testSliceElementCoercionRejected`, `testSliceWholeArrayConflict`; binary rc=0. |
| R2 `StorageDead` behavior | **PASS** | `src/analysis/borrow.cpp:914-921` has no access/suspension check; `testMovedReferenceStorageDeadAllowed`, `testReborrowParentStorageDeadAllowed`; referent death still E0405. |
| R3 return after `StorageDead` | **PASS** | `checkReturn` `:988-992`; `testStorageDeadReturnRejected` asserts E0405=1. |
| R4 regions per function | **PASS** | `testRegionsArePerFunction`; E0405=0. |
| R5 call loans/outlives closure | **FAIL** | F1 shows a joined result keeps only one loan; F5 shows composition is not a true closure. Depth-2 test and composition-disabled failure check pass. |
| R6 round-4 artifact/request | **PASS** | `REVIEW_ROUND_4.md` present; `REVIEW_REQUEST.md` points to `FIXES_ROUND_5.md`, `REVIEW_ROUND_4.md`, `REVIEW_ROUND_5.md` and correct evidence. |
| R7 E0402 move-origin label | **PASS** | `src/analysis/borrow.cpp:748-752` adds the moved-span label; `testProjectedMoveMarksSourceMoved` checks labels. |
| R8 disjoint parent-field tests | **PASS** | `tests/unit/borrow_test.cpp:1359-1397`; both access disjoint fields and move the child after the access; E0407=0. |
| R9 projected `Move` marks source | **PASS as specified** | `ownership.cpp` write-through-ref handling; `testProjectedMoveMarksSourceMoved` E0402=1 with label. New overreach recorded as F6. |
| R10 shim/duplicate guard | **PASS** | `src/analysis/ownership.cpp:807-817` preserves `code + " at " + file:byte_start + ": " + message`; no duplicate slice guard remains. |

## Gate and regression evidence
- Diff identity: `git diff --cached -- . ':(exclude)reports/m6/M6.diff' ':(exclude)reports/m6/diff.sha256'` = `bf1099498bfb3c85f516988530bc9b3e952e010f1bea34942a3fcd44698b567b`, equal to `reports/m6/diff.sha256`; worktree has no unstaged changes.
- `checks.tsv`: 62/62 PASS, only expected non-zero `unknown-command` actual 2.
- `test_counts.tsv`/logs: 9 compiler configurations × 16 ctest, all “100% tests passed, 0 tests failed out of 16”.
- Borrow suite: 70 tests, `langc_borrow_tests` exit 0; frontend/sema/ownership/ssa/runtime/support binaries all exit 0 (M1–M5 regressions).
- Freshness: sources 05:25, binaries 05:30, checks 05:41. A direct ctest rerun could not write `LastTest.log` because the worktree is read-only; saved logs were used. No repository files were edited or staged.

`NEEDS_CHANGES`: F1 is a soundness hole; F2/F3 are false rejection/carrier corruption. Not an owner blocker — these are implementation defects with test-level acceptance criteria.
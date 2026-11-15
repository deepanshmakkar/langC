MILESTONE: M6
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 1  MINOR: 1
FINDINGS: M6-R7-1 `src/analysis/borrow.cpp:151-156`/`:185-199`; M6-R7-2 `src/analysis/borrow.cpp:870-1000`; M6-R7-3 `src/analysis/borrow.cpp:266-279`, `tests/unit/borrow_test.cpp:1443-1496`
EVIDENCE: `/tmp/agents/m6probe/probe6.cpp`, `probe7.cpp`, `probe10.cpp`, `probe8.cpp`, `borrow_nocompose.cpp`; `reports/m6/checks.tsv`, `reports/m6/test_counts.tsv`, `reports/m6/logs/`, `reports/m6/M6.diff`, `reports/m6/diff.sha256`

## F1–F6 independent result

- **F1 — CONFIRMED FIXED.** Joined call result conflicts with both referents: write x E0404@30, write y E0404@31; `StorageDead` x E0405@32, y E0405@33.
- **F2 — CONFIRMED FIXED.** Parameter- and static-tied results returned directly or through 3 calls produce E0405=0.
- **F3 — CONFIRMED FIXED as scoped.** `a=&x; b=&mut y; Copy a -> *b; StorageDead(x); use a` gives E0405@27. The source carrier survives the projected copy.
- **F4 — CONFIRMED FIXED.** Three-call chain: 6 unique outlives pairs, constraints deduped, repeated analysis stable; four-call chain 10 unique; loop chain stable.
- **F5 — REFUTED on acceptance.** Composition code is present, but a composition-disabled build passes the full borrow suite; the test does not require the closure. See M6-R7-3.
- **F6 — CONFIRMED as specified.** `move out = *r; copy x,r` reports E0402=0.

## Findings

### M6-R7-1 — CRITICAL: reference storage/reload through deref places loses loan provenance

**Locations:** `src/analysis/borrow.cpp:151-156` (`copySource` uses only `source_place.local`), `src/analysis/borrow.cpp:185-199` (Copy early-returns for projected destinations and copies only whole-local reference state), `src/analysis/borrow.cpp:236-302` (Call result inherits the pointer local's loans, not pointee storage metadata). The MIR verifier `src/mir/mir.cpp:402-530` accepts projected Copy/Move destinations.

**Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md` §5.2 line 141 — copying/assigning a reference propagates its loan set; §6.2 line 192 — “storage and reload are one atomic ownership event over the logical carrier”; §10 line 323 — every discovered unsound acceptance is a blocker plus a minimized regression test. `01_LANGUAGE_SPEC.md:181-183` and §8.3 (`:373-376`) allow nested references and reference-valued locals.

**Evidence:**
- `/tmp/agents/m6probe/probe10.cpp` (all shared, no invalid mutable copies): `a=&x; y=a; b=&y; StorageDead(x); out=**b` → `diags=0`. The read through `**b` is dangling.
- `probe7.cpp`: `a=&x; y=a; b=&y; c=*b; StorageDead(x); out=*c` → E0405=0; c wrongly carries the loan over y (loan 1), not the loan over x (loan 0). Control `c=y` correctly reports E0405@23.
- `probe4.cpp` mutable variant → E0405=0/E0404=0/E0402=0; `probe3.cpp` projected store `*b=a` loses the x loan; `probe2.cpp` also emits a false E0404 because the loaded reference inherits the pointer's loan.

**Correction:** Track reference-valued storage per pointee local/field (or reject when provenance is unproven). A projected Copy/Move and a load from a deref place must propagate the stored reference's loan set; liveness must treat dereference of a reference-to-reference as a use of the pointee storage. Do not substitute the pointer local's own loans. If this cannot be modeled yet, reject with E0405/E0404 rather than silently accepting.

**Acceptance:** `probe7` and `probe10` each report exactly one E0405 at the `StorageDead(x)` span; the control still reports E0405@23; no new false positives across the existing 76 borrow tests and 62 checks; add minimized regression tests for projected store, reload, and double-deref.

### M6-R7-2 — MAJOR: branch-condition reads are never checked for borrow conflicts

**Location:** `src/analysis/borrow.cpp:870-1000` (`checkInstruction` has no terminator-operand handling); `src/analysis/borrow.cpp:1012-1050` checks only Return.

**Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md` §5.4 lines 161-166 — an ordinary direct read of a place with a live mutable loan is rejected; §6.1 — points exist before/after each terminator; §6.4 step 7 line 232 — check access conflicts at every before/after program point.

**Evidence:** `/tmp/agents/m6probe/probe6.cpp`: `r=&mut b; Branch(condition=b); then move out=r` (so r is live at the branch) produces zero diagnostics. Without the borrow, also zero. A direct instruction read at the same point (`probe5.cpp`) reports E0404@12, proving the loan is active and the gap is specific to the terminator.

**Correction:** Run `checkAccess(..., "read", ...)` on the Branch condition (and audit all terminator operand reads) using the active set at the terminator point.

**Acceptance:** The probe reports E0404 at the condition span (11); the unborrowed control reports zero; a unit test covers both cases.

### M6-R7-3 — MINOR: F5 composition is untested; `chain_loan` selection is dead code

**Locations:** `src/analysis/borrow.cpp:266-279` (`chain_loan = kNoValue`, then `loan > chain_loan` can never be true because `kNoValue` is `UINT32_MAX`); `tests/unit/borrow_test.cpp:1443-1496` (`testRegionOutlivesClosure`).

**Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md` §6.3 requires a least-fixed-point region solution; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` M6 gate; `reports/m6/FIXES_ROUND_6.md` explicitly claims a composition-disabled build fails `testRegionOutlivesClosure`.

**Evidence:** `probe8.cpp` replicates the test: current source gives `loans=4 constraints=6 outlives=6 transitive(2->0)=1 E0405=0`; with only the closure loop at `src/analysis/borrow.cpp:1119` changed to `while (false)`, the output is identical. The full `borrow_test` binary built with that patched source exits 0 (76/76). Debug instrumentation shows every call reports `chain=4294967295`, so `targets = inherited` always; constraints are `(1,0)`, `(2,0)`, `(2,1)`, `(3,0)`, `(3,1)`, `(3,2)` directly, and `(2,0)` never needs composition.

**Correction:** Initialize `chain_loan` correctly (`chain_loan == kNoValue || loan > chain_loan`) or remove the dead selection; ensure the test's asserted pair requires closure; update the F5 acceptance claim.

**Acceptance:** A build with composition disabled fails `testRegionOutlivesClosure`; the normal 76-test suite and 62 checks remain green. This is a test/evidence defect, not a demonstrated behavioral unsoundness.

## Gate verification

- Diff identity holds: `git diff --cached` excluding `reports/m6/M6.diff` and `reports/m6/diff.sha256` hashes to `75d66cc66445001071f54cdb125fc0d5ab900995ecbd276f24bf482e9a62570b`, matching both the diff file and `diff.sha256`. Only staged changes exist.
- `reports/m6/checks.tsv`: 62/62 checks PASS; the only expected non-zero command is `unknown-command` (expected 2, actual 2).
- `reports/m6/test_counts.tsv`: 9 configurations, 16/16 tests each; `ctest-clang-debug.log` shows all 16 suites (including M1–M5 regression targets) passed.
- 76 borrow tests defined and invoked; `langc_borrow_tests` exits 0. Source, test, binary and log timestamps are consistent; no unstaged changes.
- Minor non-blocking observations: the region-based E0405 check at `src/analysis/borrow.cpp:1141-1147` is effectively unreachable because result carriers always carry every target loan, and `argument_loans` in the Call transfer is dead code. Neither changes the verdict.

Skipped: source-level parser behavior (documented M6 scalar-frontend limitation) — the critical probe is at the typed-MIR/nested-reference level the M6 checker is specified to cover. Risk: M6-R7-1 silently accepts a dangling reference in synthetic MIR; no repository files were edited or staged.
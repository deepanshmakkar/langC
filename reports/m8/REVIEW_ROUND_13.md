I'll start by verifying the artifact identity and reading the governing documents.Artifact identity verified: sha256 matches, HEAD = base `36e4df34f662`, changes are staged (no edits by me). Reading governing docs.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 4  MINOR: 2
FINDINGS: C1; M1–M4; m1–m2
EVIDENCE: `reports/m8/M8.diff` (sha256 matches `08bd6da2…538`), `reports/m8/REVIEW_ROUND_12.md`, `reports/m8/FIXES_ROUND_13.md`, `reports/m8/FIXES_ROUND_14.md`, `reports/m8/test_counts.tsv` (19/19 × 9 configs), plus probes under `/home/debianuser/review_scratch`.

Identity: HEAD `36e4df34f662`; artifact hash matches; `git status` shows only the implementer’s staged M8 changes. No reviewer edits.

**C1 — CRITICAL — enum proof can be bypassed on a non-success edge**
`src/ssa/typed.cpp:1613-1618` exempts the payload block when `enum_proof.block == block.id`; `src/ssa/typed.cpp:1584-1594` checks only `true_target`, and the verifier never rejects `CondBr` with `true_target == false_target`.
Probes: `ACCEPT same-block bypass` (payload precedes the tag comparison; a predecessor clobbers the enum) and `dup-edge enum proof ACCEPT` (both branch edges enter the payload block).
Spec 03:62 / SCOPE §12 (2026-11-19) require a dominating matching proof on the successful edge.
Fix: require the proof block to strictly dominate the payload block; count incoming *edges*, require the payload block’s only incoming edge to be the proof block’s true edge, reject duplicate branch targets, and require the false path not reach the payload. Acceptance: both probes must throw; the separate-block valid proof must still pass.

**M1 — MAJOR — no-phi `renameValues` is linear, not CFG-aware**
`src/ssa/typed.cpp:1995-2040` carries one `current` across `function.blocks` vector order and rewrites all later operands; `src/ssa/typed.cpp:2115-2132` only verifies afterwards.
Probes: `renameValues ACCEPT; debug operand=1 (d0=0 d1=1 d2=2): STALE d1`; a valid sibling use produced `renameValues THREW: SSA value used outside its dominator`. F14’s stale-rename claim is not substantiated.
Spec SCOPE §12 in-place renaming requires debug and cross-block uses to follow the actual definition.
Fix: use edge-sensitive reaching definitions/dominance frontier; rewrite debug uses to the def that reaches the use, inserting a phi at merges. Acceptance: stale probe yields `d2`; valid sibling probe does not throw.

**M2 — MAJOR — aggregate alias check misses direct aliases**
`src/ssa/typed.cpp:1453-1472` rejects only `PtrReinterpretUnsafe` results and identical operands.
Probes: `PtrQualify(p)` destination → `AggregateCopy(p,q)` = `ACCEPT`; `PtrOffsetUnsafe(p,0)` destination → `AggregateCopy` = `ACCEPT`; reinterpret and identical cases are rejected.
Spec 03:109-111, 230 require non-overlapping copy/move operands.
Fix: canonicalize pointer provenance/constant offsets or conservatively reject same-base, zero-offset, qualify, field/element aliases. Acceptance: qualify/offset-zero probes throw; non-aliasing copy passes.

**M3 — MAJOR — aggregate copy/move does not enforce Copy or ownership**
`src/ssa/typed.cpp:1453-1472` applies identical checks to `AggregateCopy` and `AggregateMove`; no field-Copy test and no source invalidation.
Probe: an aggregate containing a `FatRef` field is built and copied; result `agg-fatref-copy ACCEPT`. A move is indistinguishable from a copy.
Spec 03:109-111, 128, 230 require Copy-only sources, fresh destination/ownership transfer, and rejection of generic copying of live fat-ref descriptors.
Fix: reject non-Copy fields (notably `FatRef`) unless a fresh carrier is created; implement move source/drop invalidation. Acceptance: FatRef-field copy throws or gets fresh carrier semantics; move clears source.

**M4 — MAJOR — gate tests do not exercise the new positive paths**
`tests/unit/ssa_ir_test.cpp:477-595` builds malformed `AggregateCopy`, `EnumMake` (line 553), and `EnumPayload` (line 561) and only asserts a throw; `tests/unit/ssa_ir_test.cpp:409-440` is straight-line fatref only. `grep` finds no `renameValues` or `constructSsa` calls.
The 9-config 19/19 evidence therefore does not cover valid enum proofs, aggregate alias/Copy behavior, or renaming.
Spec 08 M8 gate requires every instruction family and verifier positive/negative coverage.
Fix: add the probes above as assertions, including duplicate-edge and same-block enum negatives. Acceptance: tests fail if the fixes are reverted.

**m1 — MINOR — valid fatref loop load is falsely rejected**
`src/ssa/typed.cpp:985-1062` initializes non-entry descriptor states empty and intersects predecessors; a preheader `FatrefStore` followed by a loop-header `FatrefLoad` has an initially empty latch state and never becomes initialized; load check at `src/ssa/typed.cpp:1683-1696`.
Probe: `loop-fatref-load REJECT: SSA fatref.load malformed, uninitialized, or type-mismatched descriptor` for a valid preheader-store/loop-load function.
Spec 03:123-128. Fix: use standard must-analysis initialization/loop fixpoint (or seed loop headers from preheaders). Acceptance: valid loop load passes; genuinely uninitialized loop load still fails.

**m2 — MINOR — valid enum overwrite is falsely rejected**
`src/ssa/typed.cpp:1560-1572` marks `invalidated` for any dominating different-variant `EnumMake` and never clears it for a later matching make.
Probe: make variant 1, then variant 0, tag/payload variant 0 → `overwrite enum REJECT: SSA enum.payload malformed or missing variant proof`. This is the prior N1 over-rejection, still present.
Spec 03:62. Fix: track the latest dominating make per destination; only reject when the latest make differs or a different make occurs between the matching make and the payload. Acceptance: overwrite v1→v0 passes; v0→v1 fails.

Verified correct: valid separate-block enum proof `ACCEPT`; dynamic tag, later same-block make, ordinary bypass predecessor, and intervening `memcpy` all `REJECT`; FatRef value return `REJECT` (`SSA fat reference must return through hidden sret`), hidden sret `ACCEPT`. The remaining defects are unsound acceptances (C1, M2, M3) and incomplete renaming/test evidence, not owner-level scope decisions.
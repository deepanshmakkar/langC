I'll start by establishing the repository state, diff identity, and reading the normative spec sections.Diff identity verified: staged diff (excluding `reports/m5/diff.sha256`, `reports/m5/M5.diff`) hashes to `b6251c5a…`, matching both the recorded file and `reports/m5/M5.diff`. Now the normative spec.Now the MIR lowering and driver/SSA integration.MILESTONE: M5
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 4  MINOR: 7
FINDINGS: M5-01 … M5-13
EVIDENCE: `reports/m5/M5_IMPLEMENTATION.md`, `reports/m5/REVIEW_REQUEST.md`, `reports/m5/checks.tsv`, `reports/m5/test_counts.tsv`, `reports/m5/run_checks.out`, `reports/m5/logs/`, `tests/unit/ownership_test.cpp`

I independently verified the staged diff identity: both `reports/m5/M5.diff` and the staged-byte recipe (excluding `reports/m5/diff.sha256` and `reports/m5/M5.diff`) hash to `b6251c5ae23acafb98ff3f4044be69937e46e0228212505821264fef9f910ba8`. `git diff --cached --check` and `clang-format --dry-run --Werror` pass. Direct unit binaries pass. I could not independently rerun the 9 ctest configurations: the build tree is read-only (`CMake Error: Cannot open file for write: .../Testing/Temporary/LastTest.log.tmp`). The logs are internally consistent with 61/61 checks and 9×15 ctest, but I do not treat that claim as independently verified.

## Findings

### M5-01 — CRITICAL — terminator operands are never checked
**File:** `src/analysis/ownership.cpp:224-290` (no terminator handling); `src/analysis/ownership.cpp:329-338` handles only Return drops.
**Spec:** `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md:68-93` (§3.2 read requires `{I}`), `:95-117` (§4 use after move), `:285-330` (E0402).
**Evidence:** Compiled a synthetic CFG against `src/analysis/ownership.cpp`:
- `StorageLive x; ConstInt x; Move x->y; Return x` produced `diags=0, inserted_drops=1`; expected exactly one E0402 on the returned moved local.
- `StorageLive x; ConstInt x; Move x->y; Branch condition=x` produced `diags=0`; expected E0402 on the condition read.

`checkBlock` iterates only `block.instructions`; `MirTerminator::condition` and `Return.value` are not checked at all. This is a false negative in the central use-after-move rule. The current accepted source subset is Copy-only, so it is latent at source level, but M5's MIR-level checker accepts invalid MIR and the gate is exactly about use-after-move.

**Correction:** Check `Branch.condition` and `Return.value` through the same `requireRead` path; treat a by-value return of a needs-drop local as a move (set `{M}`) and exclude it from the drop loop.
**Acceptance:** Both CFGs above produce exactly one E0402; a return of a moved local emits no drop for that local.

### M5-02 — CRITICAL — Return drops the value being returned
**File:** `src/analysis/ownership.cpp:329-338`.
**Spec:** `02_OWNERSHIP...:258-284` (§9.1 “moved value is not dropped at the old location”; §9.2 steps 3, 7).
**Evidence:** Synthetic function `fn f(x: needs_drop) { StorageLive x; ConstInt x; return x; }` produced `diags=0, inserted_drops=1`, with final instruction sequence `ConstInt x; Drop x; Return x`. The returned value is destroyed before the terminator reads it. The loop inserts a drop for every needs-drop local with `{I}`, including `block.terminator.value`, and the runtime test helper never models a return-value read.

**Correction:** Treat `Return.value` as a by-value move: require exactly `{I}`, set `{M}`, then emit drops for the remaining needs-drop locals in reverse order.
**Acceptance:** Returning an initialized needs-drop local inserts 0 drops for that local; returning a moved local reports E0402 and inserts no invalid drop.

### M5-03 — MAJOR — overwrite drop is inserted before RHS evaluation
**File:** `src/analysis/ownership.cpp:315-327`.
**Spec:** `02_OWNERSHIP...:258-284` (§9.2 step 4: “after RHS evaluation and before the new write”).
**Evidence:** Synthetic `x: needs_drop; ConstInt x; Binary dest=x, lhs=x, rhs=x; Return` produced the sequence `ConstInt x; Drop x; Binary x,x; Drop x`. The first drop runs before the Binary reads `x`, so `x = x + 1` reads a destroyed value. `M5_IMPLEMENTATION.md` admits the ordering limitation and claims the fixtures use side-effect-free writes, but a self-referential RHS is a read, not merely a side-effect concern.

**Correction:** Separate RHS evaluation from the store, or insert the overwrite drop immediately before the store after all source reads have been consumed. Do not insert it before the writing instruction unconditionally.
**Acceptance:** For `x = x + 1`, elaborated order is RHS read, then conditional/unconditional drop of old `x`, then write; re-analysis is idempotent and does not report E0402.

### M5-04 — MAJOR — fixed-point worklist can skip reachable successors
**File:** `src/analysis/ownership.cpp:179-190`.
**Spec:** `02_OWNERSHIP...:68-93` (§3.2 deterministic worklist least fixed point over all CFG edges).
**Evidence:** Synthetic `local x; entry: StorageLive x; Jump body; body: Copy x->x; Return` produced `diags=0, inserted_drops=0`; expected E0401 on the reachable `Copy`. The code does `if (state == out[id]) continue;` before marking successors reachable/enqueuing them. A first-processed entry whose `out` equals the all-`U` initial value never propagates reachability to its successors.

**Correction:** Seed CFG reachability independently of state changes, e.g. mark successors reachable when processing a reachable block regardless of `state == out[id]`, and enqueue on first reachability.
**Acceptance:** The CFG above reports E0401; every successor of a reachable block is processed even when its state equals the all-`U` default.

### M5-05 — MAJOR — E0409 only enforced for Move, not other writes
**File:** `src/analysis/ownership.cpp:245-267` (E0409 inside `case Move`); `:285-287` (`default: writeLocal`); `:228-243` (ConstInt/Copy/Binary/Call writes).
**Spec:** `02_OWNERSHIP...:58-66` (§3.1 assignment only to mutable place), `:285-330` (E0409).
**Evidence:** Synthetic immutable local `x` (`mutable_binding=false`) with `ConstInt x; ConstInt x; Return` produced `diags=0`; expected exactly one E0409 on the second initialization. `tests/unit/ownership_test.cpp:348-360` only tests `Move source->target`, so the test suite does not catch this.

**Correction:** Centralize write legality in `writeLocal`: if the destination is already `{I}`/`{M}` and `!mutable_binding`, report E0409 for every write kind, with defined precedence relative to source-read errors.
**Acceptance:** ConstInt, Copy, Binary and Call writes to an already-initialized immutable local each produce exactly one E0409; the first initialization remains legal.

### M5-06 — MAJOR — diagnostics lack required origin and predecessor labels
**File:** `include/langc/analysis/ownership.h:12-17` (`InitializationDiagnostic` has one span); `src/analysis/ownership.cpp:204-222` (`addDiagnostic`/`requireRead`).
**Spec:** `02_OWNERSHIP...:68-93` (§3.2 mixed states include predecessor labels), `:285-330` (§10 “Each diagnostic includes the offending use and origin move/borrow/assignment; secondary labels…”).
**Evidence:** E0402 is only “`x` is used after move” on the use span; there is no origin move span, no assignment span, and no predecessor label for `{U,M}`/`{U,I}` joins. `InitializationDiagnostic` has no field capable of carrying a secondary label. Tests assert only codes (`hasCode`/`countCode`), not locations.

**Correction:** Track the origin instruction/span per local state and, at joins, retain predecessor provenance; extend the diagnostic model with secondary labels/notes.
**Acceptance:** `move x->y; read x` produces E0402 with a secondary span on the move; a maybe-initialized join diagnostic names the uninitialized predecessor(s).

### M5-07 — MINOR — drop flags are counted, not represented
**File:** `src/analysis/ownership.cpp:373-376`; `include/langc/analysis/ownership.h:19-23`; `include/langc/mir/mir.h:45-49,65-66`.
**Spec:** `02_OWNERSHIP...:95-117` (§4.3 exactly one logical flag per needs-drop local), `:272-284` (§9.2 flag lifecycle).
**Evidence:** `report.drop_flags` is only a `std::size_t` incremented per needs-drop local. `DropIfInitialized` has no flag operand and there is no flag initialization/set/clear in MIR. `runPath` simulates flags outside the IR, so the tests pass without the IR representing them.

**Correction:** Either add an explicit logical flag identity/operand to `DropIfInitialized` and encode flag init/set/clear, or document and verify the implicit-flag encoding and why no operand is required.
**Acceptance:** A needs-drop local's flag transitions are represented in MIR and checked, or the ledger/implementation note explicitly defines the equivalent CFG predicate used instead.

### M5-08 — MINOR — `DropIfInitialized` loses `{U}` in the abstract state
**File:** `src/analysis/ownership.cpp:105-109`.
**Spec:** `02_OWNERSHIP...:68-93` (§3.2 state is the non-empty powerset; conditional destruction preserves the not-initialized path).
**Evidence:** The transfer unconditionally sets the local to `{M}`. If the incoming state is `{U,I}`, the actual post-state is `{U,M}` (destroyed on the I path, still U on the U path). This can turn a later read from E0401 into E0402 and produces misleading join labels. No test covers a read after a conditional drop of a maybe-initialized local.

**Correction:** Compute `state = (old & kUninitialized) | kMoved` when old contains `kInitialized`, preserving `kUninitialized`; do not set M when the local was only U.
**Acceptance:** `{U,I}` followed by `DropIfInitialized` followed by a read reports E0401 because U is still present, not E0402.

### M5-09 — MINOR — MIR place model is incomplete versus the required place/projection set
**File:** `include/langc/mir/mir.h:25-34`.
**Spec:** `02_OWNERSHIP...:25-56` (§2 roots LocalId|GlobalId|StaticId; Field|ConstantIndex(uint64)|DynamicIndex(ValueId)|DerefSharedRef|DerefMutableRef|DerefRawPointer).
**Evidence:** `MirPlace` has only a local root. `MirProjection` has `Field`, `Index` with `uint32`, and a single `Deref` with no shared/mutable/raw distinction. M5 source constructs none of these, but the milestone is explicitly “places/projections.”

**Correction:** Complete the data model, or record an explicit milestone deferral with owner approval rather than leaving the model silently narrower than the normative enum.
**Acceptance:** The model can represent every spec root/projection, or the ledger documents the exact deferred subset and its gate.

### M5-10 — MINOR — no post-drop MIR verifier/drop-coverage check
**File:** `src/analysis/ownership.cpp:342-366` (`verifyCopyOnly` only rejects non-Copy/M5 constructs); no verifier of elaborated drop coverage.
**Spec:** `02_OWNERSHIP...:272-284` (§9.2 step 8: post-drop MIR verifier with complete drop coverage, moved/uninit never dropped, flag cleared, idempotence).
**Evidence:** `checkDrops` is not a drop-coverage verifier; it rejects M5 opcodes via `verifyCopyOnly`. Tests use `runPath` to simulate flags rather than verifying the elaborated MIR graph.

**Correction:** Add a post-elaboration verifier over reachable exits: every needs-drop local initialized on a path is dropped exactly once; moved/uninitialized locals have no drop; `DropIfInitialized` is only used where the flag may be false.
**Acceptance:** A deliberately corrupted elaborated CFG (missing drop, duplicate drop, drop of moved local) is rejected by the verifier.

### M5-11 — MINOR — test coverage leaves the main defects unexercised
**File:** `tests/unit/ownership_test.cpp:242-259,261-284,286-314,316-330,348-360,362-375,377-393,395-409`.
**Spec:** `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:46-50` (M5 gate: use-after-move, reinitialization, conditional initialization, exact destructor counts).
**Evidence:** The suite covers a plain move, a second move, maybe-init read, move-then-reinit, conditional init, loop backedge, StorageDead, reverse parameter order, Move-to-immutable, partial Move, benign idempotence, and unreachable blocks. It does not cover Branch condition reads, Return value reads, Return of a needs-drop local, overwrite of an initialized local, non-Move immutable writes, `DropIf` state preservation, or origin spans. All tests use `assert`, and CMake compiles this target with `-UNDEBUG`; that avoids NDEBUG false passes, but the missing cases remain.

**Correction:** Add minimized CFGs for M5-01 through M5-05 and M5-08, including a return-value case and a self-referential overwrite; assert diagnostics and elaborated instruction order.
**Acceptance:** Each new test fails on the current implementation and passes after the corresponding correction.

### M5-12 — MINOR — M5 diagnostics are preempted by the M4 verifier and file attribution is single-source
**File:** `src/driver/main.cpp:159-165`; `src/mir/mir.cpp:357,429`.
**Spec:** `02_OWNERSHIP...:285-330` (§10 diagnostics), M5 driver integration.
**Evidence:** `verifyInitialization` runs before `analyzeInitialization`. It throws `std::runtime_error("MIR use of uninitialized local")` (line 429) and `"MIR loop is not supported by the MVP"` (line 357), caught as an internal error (exit 3), so source-level E0401 and loop-backed M5 behavior cannot be observed end-to-end. Also, every MIR diagnostic is assigned `compilation.frontend.source->path()` (line 165), which is wrong for spans from imported source files.

**Correction:** Keep the structural verifier but replace/relax the initialization precheck with the M5 analysis, add an end-to-end negative fixture, and map `Diagnostic.file` from the span’s source, not always the first source.
**Acceptance:** `langc check` on a source-level uninitialized/maybe-initialized case returns 1 and prints E0401 with the correct file/span; a multi-file diagnostic points into the correct file.

### M5-13 — MINOR — index/operand assumptions are unchecked
**File:** `src/analysis/ownership.cpp:381-385` (uses `block.id` as the `in`/`reachable` index), `:280-284` (DropIfInitialized silently ignores an out-of-range local).
**Spec:** `02_OWNERSHIP...:25-56` (well-formed places), M5 verifier expectations.
**Evidence:** States are vectors indexed by block index, but the code indexes them with `block.id`; lowering happens to set `id == index`. A malformed/permuted MIR can silently check the wrong state. `DropIfInitialized` with `kNoValue` is a no-op with no diagnostic, unlike `Drop`, which reports “invalid local” through `requireRead`.

**Correction:** Iterate by vector index and use `function.blocks[index].id` only for CFG edges, or reject non-canonical IDs in the MIR verifier; validate all drop operands.
**Acceptance:** The verifier rejects non-contiguous/out-of-range block IDs and DropIfInitialized with `kNoValue`.

### M5-14 — MINOR — StorageLive/StorageDead use `source_place`, unlike all other writes
**File:** `src/analysis/ownership.cpp:268-273`; `tests/unit/ownership_test.cpp:87-99`.
**Spec:** `02_OWNERSHIP...:25-56` (place operand convention).
**Evidence:** `StorageLive`/`StorageDead` read `inst.source_place.local`, while ConstInt/Copy/Binary/Call/Move use `dest`. The tests follow the implementation, so this is internally consistent today but is an API trap for the SSA/lowering/verifier work.

**Correction:** Choose one place field for storage operations and document/enforce it.
**Acceptance:** The MIR verifier enforces the convention; SSA lowering and tests use the same field.

## Verdict rationale

There are no `OWNER_BLOCKER` issues: all findings are ordinary implementation, evidence, or conformance defects within M5. The gate evidence is strong for the narrow synthetic cases it covers, and diff/format identity is clean, but the ownership checker still accepts invalid MIR on terminators, destroys a returned needs-drop local, orders overwrite drops before RHS reads, and can skip reachable blocks in its fixed point. Those are gate-relevant correctness defects, so `NEEDS_CHANGES`.
# M10b research record

Scope: the memory-optimization substrate approved on 2026-11-23 (owner decision m03767, design
`reports/m10b/PROPOSAL.md` revision 10). Every claim below is backed by a command recorded in
`reports/m10b/checks.tsv` or a file named here. Base commit `578c1ae`; the implementation commit is
recorded in `PROJECT_LEDGER.md` once the independent review passes.

## Environment

- Host: Debian WSL2, Linux 6.18.33.2-microsoft-standard-WSL2, 14 cores.
- Compilers: gcc 14.2.0, clang 19.1.7; CMake presets `debug`, `release`, `asan`, `ubsan`, `asan-ubsan`.
- Backend: the driver runs `clang++ -O0` on the emitted LLVM IR (`src/driver/main.cpp`), so LLVM
  optimization is controlled and excluded from the measurements.
- Corpus: 9 programs in `tests/m4/corpus`, 6 in `reports/m9/workloads`, 1 in `reports/m10/workloads`
  (16 total). No program in this corpus allocates slots: the source language has no addressable
  memory syntax, which is why the memory passes are exercised with IR fixtures.
- Baseline: worktree at `build/m10b/base` checked out at `578c1ae`, release preset built with the
  same toolchain; measurements in `reports/m10b/baseline_578c1ae.tsv`.

## M10 requirement coverage

| Requirement (`SCOPE.md:414`, spec M10 row) | Status | Where |
| --- | --- | --- |
| stack-slot promotion | implemented (O1) | `slotPromote`, `m10b.promote.1`, `testSlotPromoteSingleStore` |
| SROA | implemented (O2) | `sroa`, `m10b.sroa.1`, `testSroaSplitsAggregateSlot` |
| conservative alias analysis | implemented (analysis, not a stage) | `aliasOf`, `m10b.alias.1`, `testAliasModel` |
| ADCE | accepted M10a implementation-level deviation (owner-approved) | `adce`, `m10.adce.1` |
| loop canonicalization | implemented in M10a | `canonicalizeLoops`, `m10.loop.1` |
| LICM | implemented in M10a (pure non-trapping ops) + `load-licm` (O2) | `licm`, `loadLicm` |
| induction-variable simplification | implemented in M10a | `ivSimplify`, `m10.iv.1` |
| budgeted inlining | implemented in M10a | `inlineFunctions`, `m10.inline.1` |
| load CSE, store forwarding, dead-store elimination | implemented (O2) | `loadCse`, `storeForward`, `deadStoreElimination` |

## Per-transformation record

### 1. Slot promotion (`m10b.promote.1`, O1)

- Motivation: a slot that exists only to hold a value between blocks is pure overhead; promoting it
  lets the value flow directly and removes the alloca, its stores and its loads.
- Hypothesis: with one dominating store, replacing loads by the stored value is semantics-preserving
  even across calls, because the stored value is an SSA value already computed.
- Preconditions: a scalar slot (`slot.aggregate == kNoValue`); exactly one store; at least one load;
  the store's block dominates every load block (same block: store index < load index). Postconditions:
  no load/store/alloca for that slot, remaining values compacted, effect declarations untouched.
- Alternatives: (a) promote multi-store slots with phi insertion at joins — deferred, needs
  dominance-frontier phi construction and would duplicate M10a GVN work; (b) promote without the
  load count — rejected: this pass set does not remove slot writes, so promoting a store-only slot
  erased the last access (the write stays as DCE's responsibility)
  (this was a real defect, found by the `no-store-root` mutant staying green, fixed by requiring
  `!loads.empty()` and pinned by `testStoreIsDceRoot`).
- Implementation: `src/ssa/opt.cpp` `slotPromote`; erases from the highest index down, then
  `compactValues` renumbers values (V5 ties `Address` values to `Alloca` results).
- Tests/evidence: `testSlotPromoteSingleStore` (accept + two-store negative),
  `testSlotPromoteAcrossBlocks` (store block dominates the load block), `testSlotPromoteRejectsLoadBeforeStore`
  (load executes before the only store), `testSlotPromoteDeclinesAggregate` (aggregate slot left intact at
  O1); mutants `no-slot-promote`, `promote-dominance-reversed`, `promote-aggregate-allowed` (all rc 134).
- Limits: no phi insertion, so loops with multiple stores are untouched; aggregate slots are left to
  SROA; slot promotion declines store-only slots because it never removes slot writes (DCE keeps
  the store, so nothing here could preserve it).
- Failure found in review: the first implementation tested `dom[store][load]`, i.e. the reverse
  direction, which promoted loads that ran before the store and returned the later value. Fixed to
  `dom[load][store]` and pinned by the two new tests plus a direction mutant.

### 2. SROA (`m10b.sroa.1`, O2)

- Motivation: an aggregate slot read/written field-wise is better represented as scalar slots, which
  enables slot promotion and CSE per field.
- Preconditions: aggregate slot with ≥2 fields and one alloca; the aggregate layout is canonical (V2).
  Postconditions: one scalar slot + alloca per field, every access rewritten to `offset 0` with the
  field width, slot ids rebuilt and accesses remapped.
- Alternatives: field-level GVN without slot splitting (kept simpler), or partial splitting (only
  fields that are accessed) — rejected for now: unconditional splitting keeps the mapping trivial and
  the aggregate is already dead after the rewrite.
- Implementation: `src/ssa/opt.cpp` `sroa`.
- Tests/evidence: `testSroaSplitsAggregateSlot`, mutation `no-sroa` (rc 134).
- Limits: fields are never reordered; initialization/drop semantics are unchanged (drop is not yet in
  the optimized IR).

### 3. Conservative alias analysis (`m10b.alias.1`, analysis query, no stage)

- Motivation: the memory passes need a defensible alias answer; being conservative is acceptable
  because the passes only act on provable identities.
- Decision rule: identical `(slot, offset, width)` → `MustAlias`; same slot, other overlapping
  ranges (including one field starting inside another) → `MayAlias`; distinct slots and disjoint
  byte ranges of one slot → `NoAlias`; anything that is not a memory access, and the fall-through
  default → `MayAlias`.
- Alternatives: address provenance/escape analysis over slots (overkill: addresses cannot leave the
  function by V9, so slot identity is already the strongest fact), or a points-to set (needs
  allocation-site tracking that M11 will provide).
- Tests/evidence: `testAliasModel` over hand-built instruction pairs (same slot/disjoint range,
  distinct slots, non-memory operands); the ambiguity rows are analysis-level because verified IR
  satisfies V4/V6 and never produces malformed pairs.
- Limits: no cross-function alias information exists. The analysis is a stateless query
  (`aliasOf`) that `store-forward`, `load-cse`, `dse` and `load-licm` call at each alias check, so
  it has no pipeline stage: round 8 found the former `alias` stage computed and discarded its
  answers (`reports/m10b/FIXES_CODE_ROUND_8.md`).

### 4. Store forwarding (`m10b.sf.1`, O2) and load CSE (`m10b.lcse.1`, O2)

- Motivation: redundant loads are the most common memory-optimizable pattern; the typed verifier
  keeps IR well-formed either way, so only the shape changes.
- Preconditions: same block, identical slot/offset/width, no intervening call or may-alias writer
  (forwarding); for CSE the earlier load must still be valid. Postconditions: the load disappears and
  its uses take the earlier value.
- Alternatives: cross-block forwarding via available expressions — rejected: needs a memory SSA or
  alias-aware dataflow that the current IR does not support (`reports/m10b/TRACEABILITY.md`).
- Tests/evidence: `testStoreForwardSameBlock` (a call between store and load blocks forwarding),
  `testLoadCseSameBlock`, `testLoadCseRespectsCall` (round 10: two loads with a call between them
  stay two); mutants `no-store-forward`, `no-load-cse`, `store-forward-barrier`,
  `load-cse-call-barrier` (rc 134). The `store-forward-barrier` mutant exists because the
  `prior.kind == Call ||` disjunct turned out to be redundant: `aliasOf` answers `MayAlias` for any
  non-access instruction, so one condition covers calls and effect-bearing writers alike.
- Negative results: the first fixture returned an unused load, so DCE legitimately deleted it and the
  test proved nothing; the fixture now returns the surviving load's value.

### 5. Dead-store elimination (`m10b.dse.1`, O2)

- Motivation: a store that is overwritten before any read is dead.
- Preconditions: a later store with identical slot/offset/width in the same block, no intervening
  aliasing load, call or write. Postconditions: the earlier store is erased; the later one stays.
- Alternatives: global store liveness — needs memory SSA; rejected for M10b.
- Tests/evidence: `testDeadStoreEliminationSameBlock`, `testDeadStoreRespectsCall` (round 10: a
  call between two identical stores keeps both); mutants `no-dse`, `dse-call-barrier` (rc 134).
- Removed guard: the former "intervening aliasing load" branch could never fire. `store-forward`
  runs earlier in O2 (`load-cse`, which only removes loads, sits between them) and removes every
  load that reads the exact access being killed, and V5/V6/V11 admit no other overlapping access to
  one slot, so deleting the branch keeps the suite green (`FIXES_CODE_ROUND_10.md`,
  `M10b-R10-m1`).
- Precondition wording: the stage relies on that pipeline order. Invoked on its own against
  `store; load; store`, it would erase the store while the load survives; it is private and only
  reachable through `optimize` after `store-forward` (round 11, `M10b-R11-F5`).

### 6. Load LICM (`m10b.licm.2`, O2)

- Motivation: a load whose address is never written inside a loop dominates the loop and can be
  hoisted to the preheader (spec `03_IR_AND_OPTIMIZATION_SPEC.md` LICM row: "loads require a
  no-alias/no-write proof").
- Preconditions: natural loop with a preheader; no store to the load's address and no
  memory-writing call anywhere in the loop. Postconditions: the load executes once per entry.
- Alternatives: hoist when the loop has no writes at all (weaker, rejected), or hoist loads guarded
  by a condition (unsafe without control dependence reasoning).
- Implementation detail: members are a `std::vector<bool>`; iterating it directly yields indices 0/1
  instead of member blocks (a real bug that made the pass silently skip loops, fixed by index loops).
- Tests/evidence: `testLoadLicmHoistsInvariantLoad` (hoists the load of a never-written slot while a
  second store outside the loop keeps promotion from firing), `testLoadLicmRespectsStore` (a store
  to the same slot inside the loop blocks the hoist), `testLoadLicmRespectsCall` (a memory-writing
  call inside the loop blocks the hoist); mutants `no-load-licm`, `load-licm-store-barrier`,
  `load-licm-call-sentinel` (rc 134). Round 10 found the two barrier branches unpinned: deleting
  either kept the suite green, because the only load-licm fixture had neither a store nor a call in
  the loop.

## Failed experiments and reversals (kept, not hidden)

1. Store-only slot promotion erased the last access and with it the alloca and its write; under the
   no-escape substrate such a write has no observer, but removal belongs to DCE, not promotion
   (fixed by `!loads.empty()`, pinned by
   `testStoreIsDceRoot`; the `no-store-root` mutant originally survived, which is how the
   defect surfaced).
2. `naturalLoops` walked past the header into unrelated predecessors, which put the pre-loop store
   inside the "loop" and blocked LICM. Fixed by keeping only nodes the header dominates; the
   dominance matrix is indexed `dom[dominated][dominator]`.
3. `loadLicm` iterated `std::vector<bool>` members as if they were block ids (0/1), so it inspected
   the entry and header only. Fixed by indexed loops.
4. The first `testInlineRefusesSlotCallee` callee was itself promotable, so inlining was allowed and
   the test measured nothing; the callee now has a call barrier and two stores.
5. The first inline fixture reused a parameter id and had arity-mismatched calls; corrected.

## Cost of the work

- Compilation: no measurable change (the full gate rebuilds and passes at the same presets; the
  optimized compiler adds one pass to O1 and six to O2, all linear scans).
- IR: identical to `578c1ae` for every source workload (48/48 byte-equal), so no regression is
  hidden behind the new passes.
- Runtime: not claimed. The backend is `clang++ -O0`, the corpus is dominated by process start-up
  and linking, and IR-level fixtures cannot demonstrate speed. Executable sizes: O1 and O2 are
  byte-equal on all 16 workloads in our build; O0 differs from O1 on `neg_expr`, `neg_literal`,
  `neg_local` and `fold_chain` (16232 → 15904 B). The baseline column is not comparable — its
  binaries drift by −96 B (−104 B on `factorial`) with byte-identical IR, and
  `baseline_578c1ae.tsv` has 15 rows (`inline_phi` absent), so no size claim is made against it.

## What would falsify the current claims

- A source program that allocates a slot and is miscompiled at O1/O2 (none exists yet).
- A verified slot IR where a memory pass changes an observable effect (each pass has a mutant).
- Any per-level IR byte difference for the existing corpus (`byte_equality.tsv`).

## Post-review refinements (rounds 1-2, ... round 10)

- **Barriers are the easiest guards to leave unpinned (round 10, `M10b-R10-M1`/`-M2`)** — five
  memory-writer barriers (store-forward, load-CSE, DSE, load-licm call sentinel, load-licm store
  arm) had no fixture that failed when the branch was deleted; the existing fixtures always had a
  more specific rewrite eat the pattern first. Lesson: a barrier needs a *pair* fixture
  (access, writer, access) whose second access survives, not a single-access fixture. Two more
  findings came from the same review: a redundant `prior.kind == Call ||` disjunct (aliasOf is
  already conservative for non-accesses, so it was merged into one condition) and a randomized-test
  claim that only held for two of six memory passes. Records:
  `reports/m10b/FIXES_CODE_ROUND_10.md`, mutants 44/44 killed.

## Post-review refinements (rounds 1-2, ... round 8)

- **Randomized memory evidence (round 8, `M10B-M1`; corrected round 9, `M10B-R9-2`)** — the
  proposal promised a randomized generator extended with slots/loads/stores, but `randomProgram`
  had stayed scalar-only and the memory stages are O2-only, so six transformations had no
  randomized coverage at all. Round 8 added `randomMemoryProgram`/`testRandomizedMemoryInvariants`
  (200 seeds, O2, `verify_each_pass`, forced access-kind coverage, per-slot access assertion), but
  that generator produced only a forward-only diamond chain: `naturalLoops` was always empty, so
  `load-licm` never fired, and nothing asserted that any memory pass had fired at all. Round 9
  appended a fixed canonical loop with an invariant load and a store to a *different* slot (the
  load must be hoisted into the preheader; with `loadLicm` disabled the test aborts at
  `memory iteration 0: loop load not hoisted`), added a dead-alloca-free slot-id assertion after
  the final stage, and made the test require that slots, loads and stores each drop across the 200
  seeds. Residual limits, recorded in `M10B_IMPLEMENTATION.md` §5: no calls in the randomized half
  (call barriers are fixture-only) and no execution; the loop half is a fixed program. Lesson: a
  generator that is merely *memory-shaped* is not coverage — each claim needs an assertion that
  fails when the transformation is disabled.


- **Slot promotion dominance (round 1, F1)** — the first implementation tested `dom[store.block][load.block]`, i.e. the opposite direction, and promoted loads that ran before the store. A memory pass's preconditions are only as good as the dominance query behind them; `dominators()` is indexed `dom[block][dominator]`, and the fixed line is now pinned by `testSlotPromoteRejectsLoadBeforeStore` and the `promote-dominance-reversed` mutant. Kept as a documented failure: the defect was invisible to verification because the IR stayed well-formed.
- **SCCP and memory (round 2, C1)** — treating `Load` as "not yet modelled" (lattice state 0, dropped by `update`) let a load-derived phi edge contribute nothing, so the phi collapsed to the other arm. Rejected alternative: giving SCCP a memory lattice (real effort, belongs with memory SSA in M10b's deferred set). Chosen: `Load`/`Alloca` are `Overdefined`, so no value derived from memory folds; `testLoadValueIsNotFolded` and the `sccp-load-overdefined` mutant pin it.
- **DCE and allocas (round 2, M1)** — an alloca is not a pure value definition: it owns the slot and the zero-initialisation store, and erasing it left Address values without an alloca (`SSA address values must be alloca results`). DCE now never removes it; `testDceKeepsAlloca` and the `dce-erases-alloca` mutant pin it. Rejected alternative: dropping the whole slot with its accesses in DCE (correct but duplicates slot-pruning logic that belongs to a dedicated slot pass).
- **Zero-initialisation (round 1, F3)** — decided the backend materialises the zero store (one `store <slotType> zeroinitializer` per alloca) rather than relying on an implicit contract, so slot semantics do not depend on which optimizer ran; `langc_llvm_memory_tests` counts the stores and the gate compiles the emitted module with `clang -x ir`.
- **Alias granularity (round 1, F8)** — identical `(slot, offset, width)` accesses answer `MustAlias`; the memory passes treat it like `MayAlias`, so the extra precision is visible to analyses only. Kept because the proposal's table lists it and future memory-SSA work will need it.

# M10b — scope and implementation design proposal

Status: proposal only, revision 10 (after `REVIEW_PROPOSAL_ROUND_1.md` … `_ROUND_9.md`). Nothing is
implemented. Base: `578c1ae` (M10a accepted, round 9 PASS). Normative: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80`
(M10), `03_IR_AND_OPTIMIZATION_SPEC.md` (§2.3 effects `:199-207`, memory `:281-289`, O1 `:298`, ADCE `:312`),
`SCOPE.md:414-415`, owner decision 2026-11-22, `reports/m10/TRACEABILITY.md`, `research/DECISION_LOG.md` D04/D06/D07.

## 1. What M10a left undone

| Requirement | M10a status | Gap |
| --- | --- | --- |
| Loop canonicalization / scalar LICM / IV / inlining | done (M10a, review round 9) | loads and slots need a memory model |
| **ADCE** | **partial**: dead-diamond removal only (`src/ssa/opt.cpp:1767-1832`, arms restricted to `pureNonTrapping` at `:1160`); not the control-dependence ADCE of 03 §9 (`:312`) | proposed as an **accepted deviation**, not implemented in M10b (§8, §9.5) |
| **Stack-slot promotion** | absent | needs slots + load/store |
| **SROA** | absent | needs slots, aggregate layout, offsets |
| **Conservative alias analysis** | absent | needs address tokens and slot identity |
| **"Only justified memory transformations"** | absent | four transforms, §5 |

Out of scope: fat-reference/descriptor lowering, pointer-in-memory, dynamic indexing, source types
(array/struct/pointer), loop lowering, M11 backend work.

## 2. IR expansion

### 2.1 Data (`include/langc/ssa/ssa.h`)

```cpp
struct SsaField { std::uint64_t offset, byte_size; sema::TypeKind type; };   // I32 (4) or Bool (1) only
struct SsaAggregate { std::uint32_t id; std::uint64_t byte_size, alignment; std::vector<SsaField> fields; };
struct SsaSlot {
    std::uint32_t id;
    std::uint64_t byte_size, alignment;
    sema::TypeKind element;                 // I32/Bool for scalar slots
    std::uint32_t aggregate = kNoValue;     // layout for aggregate slots, kNoValue for scalar slots
};
enum class SsaValueClass : std::uint8_t { Scalar, Address };
enum class SsaEffect : std::uint8_t {       // full spec bit set (03 §2.3), not an MVP subset
    None = 0, ReadMemory = 1, WriteMemory = 2, Allocate = 4, Free = 8,
    MayTrap = 16, NoReturn = 32, UnknownExternal = 64
};
// SsaInst::Kind gains Alloca, Load, Store
struct SsaInst {
    // ... existing fields
    SsaEffect effects = SsaEffect::None;    // set only through effectsFor()
    std::uint32_t slot = kNoValue;          // Alloca: slot id
    std::uint32_t address = kNoValue;       // Load/Store: address value
    std::uint64_t offset = 0, width = 0;    // Load/Store: constant offset, access width
};
struct SsaFunction {
    // ... existing fields
    std::vector<SsaValueClass> value_class; // parallel to values
    std::vector<SsaSlot> slots;
    std::vector<SsaAggregate> aggregates;
};
struct SsaFunctionEffects { std::uint32_t function; SsaEffect effects; };   // call effect declarations
struct SsaProgram { std::vector<SsaFunction> functions; std::vector<SsaFunctionEffects> call_effects; };
```

Two factories keep parallel data consistent: `newValue(SsaFunction&, TypeKind, SsaValueClass)` (used by the
builder and by `inlineOneCall`, whose `push_back` at `src/ssa/opt.cpp:1863` must copy the class too) and
`effectsFor(const SsaProgram&, const SsaInst&)`. Effect derivation is a table, not a guess:

| Kind | `effects` |
| --- | --- |
| ConstInt/ConstBool/Cast | None |
| Unary Negate, Binary Add/Sub/Mul/Div/Remainder | MayTrap (as `mayTrap`, `src/ssa/opt.cpp:445-460`) |
| Binary comparison / other unary | None |
| **Alloca** | **None**: stack storage is not a program-visible allocation. This matches typed `expectedEffects` (no `StackAddr` arm, `src/ssa/typed.cpp:111-161`) and keeps DCE's normative allocation roots (`03:311`) about heap/owned storage, not frames |
| Load | ReadMemory |
| Store | WriteMemory |
| Call | `ReadMemory` + `WriteMemory` + `MayTrap` + `UnknownExternal`, **or-ed with** the declared bits from `call_effects` (superset, never replacement); `ssa::build` must emit a declaration for every callee, `SsaFunctionEffects.function` is range/unique checked, and a call without a declaration is rejected by V1 |

The verifier requires `value_class.size() == values.size()` and `effects == effectsFor(program, inst)`.
Existing unit fixtures (`tests/unit/ssa_opt_test.cpp:27-90`, `tests/unit/ssa_test.cpp:41-165`,
`tests/unit/ssa_ir_test.cpp:733-787`) are migrated to these factories: a visible test change, not a
waiver. The six `ssa_test.cpp` negatives currently assert only that something threw; as part of this
work each is strengthened to assert its named diagnostic, so the named rule — not V1 or another check —
is what the fixture pins (round-2 T1, round-3 T1-SCOPE, round-4 T1-ASSERT).

### 2.2 Semantics

1. `alloca %s` in the entry block (`0`) yields an address value bound to that slot; slot bytes are
   **zero-initialized** on function entry. Scalar slots: `byte_size == alignment == width(element)`
   (4 for I32, 1 for Bool). Aggregate slots: the layout is the canonical one recomputed from `fields`
   (§2.3 V10); all accesses are exact field accesses.
2. `load %v = [%a + off]` / `store [%a + off] = %v`: `off + width <= slot.byte_size` (no overflow),
   `width` a power of two; scalar slot: `off == 0`, `width == slot.byte_size == width(element)` and
   `slot.byte_size == slot.alignment`; aggregate slot: `off == field.offset`,
   `width == field.byte_size == width(field.type)` (field offsets are canonically aligned, so no
   separate `off % alignment` rule is applied to aggregates — round-3 AGG-LAYOUT).
3. Addresses are produced only by `alloca`; they are implicitly mutable frame tokens. **No escape
   channel**: an address may not be a call argument or result, a phi, a select operand, a stored value,
   a return value, or an operand of `Unary`/`Binary`/`Cast`/a branch condition, and there are no address
   parameters. Memory is strictly intraprocedural and every access names its slot.
4. Loads/stores are ordered with respect to calls and each other: no load or store is eliminated for
   redundancy, reordered or merged without an alias proof (§5.1). An unused load may still be deleted by
   DCE (`03:207`), because loads do not trap and have no read side effect. Loads and stores do not trap;
   they carry `ReadMemory`/`WriteMemory` only.
5. Lowering emits no memory operations, so **per level** O0/O1/O2 output of the 16 workloads must equal
   the `578c1ae` baseline captured at that same level (O2 ≠ O1 on `double_neg` 549→599 B and `dup_expr`
   741→827 B is accepted M10a behaviour, `reports/m10/M10_IMPLEMENTATION.md:85-89`).
6. Inlining **refuses** callees with slots (round-2 C4): cloning would either violate entry-only alloca
   or change zero-initialization from per-call to per-caller-entry. Recorded limitation; mutation-pinned.

### 2.3 Verifier (`src/ssa/ssa.cpp`), one fixture per rule

| # | Check |
| --- | --- |
| V1 | `value_class.size() == values.size()`; `effects == effectsFor(program, inst)`; classes/effects in range |
| V2 | `alloca` only in entry; `dest != kNoValue`; `dest` class Address; slot in range; slot ids unique; exactly one alloca per slot; `slot.aggregate` in range and `SsaAggregate.id` unique/in range; scalar slot: `aggregate == kNoValue` and `element ∈ {I32, Bool}`; aggregate slot: `aggregate` valid and `element` unused |
| V3 | `load`/`store` address defined and dominating — `require_defined` (`src/ssa/ssa.cpp:505-511`) must learn `address` |
| V4 | **binding**: the address operand is exactly an `Alloca` destination; the access `slot` equals that alloca's slot |
| V5 | `off + width <= slot.byte_size`, overflow-checked |
| V6 | `width` power of two; scalar slot: `off == 0`, `width == slot.byte_size == slot.alignment == width(element)`; aggregate slot: `off == field.offset`, `width == field.byte_size` |
| V7 | domain: `SsaField.type` and scalar `SsaSlot.element` are `{I32, Bool}` only (no `Unit`/`Never`/`Error`, which have zero size) |
| V8 | `load.dest != kNoValue` and its type equals the accessed element `type`; store has no dest, its value class is Scalar and its type equals the accessed element type |
| V9 | **class closure**: an Address-class value is exactly an `alloca` destination — every other value (parameters, constants, phi/select results, load results, call results) is Scalar; address values rejected in call args/results, phis, selects, stores, returns, `Unary`/`Binary`/`Cast`, branch conditions |
| V10 | aggregate layout is **canonical**: field offsets assigned by the alignment rule (each field aligned to its own width, struct alignment = max field width, total size aligned up); `fields` are ordered and non-overlapping; `field.byte_size == width(field.type)`; `aggregate.byte_size/alignment` recomputed and compared; `slot.byte_size/alignment` equal the aggregate. Non-canonical/padded layouts are rejected |
| V11 | accesses touch scalar slots or exact fields only; no partial-field access; no access through an aggregate without a field match |

## 3. Impacts

| Area | Impact |
| --- | --- |
| Verifier (`src/ssa/ssa.cpp`) | V1–V11; `require_defined` learns `address`; existing kinds validated by `effectsFor` (existing fixtures updated) |
| **Typed projection (`src/ssa/typed.cpp`, `src/driver/main.cpp:217-218`)** | **required algorithm**: `Alloca` → typed `StackAddr` with `inst.allocation = slot.id` (unique per V2; the typed projection requires a non-`kNoValue` allocation, `src/ssa/typed.cpp:1649-1652`) and `inst.type = Pointer<element, mutable>` (the scalar/unit type `fromSsa` would otherwise derive at `:2663` is replaced) (aggregate slot → `Pointer<Aggregate>`, using one typed aggregate Type built per `SsaAggregate` with the deterministic name `"ssa.aggregate." + std::to_string(id)` and the field types in order — typed `sameType` compares names (`src/ssa/typed.cpp:249-267`), so the type must be built once per aggregate and reused by every `StackAddr` and `FieldAddr` of that slot); `Load` → for scalar slots a typed `Load` on the alloca pointer (offset 0, full width); for aggregate slots `FieldAddr(base, field_index)` then typed `Load`; `Store` likewise with mutable pointer (`src/ssa/typed.cpp:1364-1368` requires `mutable_qualifier`; `:1712-1733` requires exact type match and rejects Aggregate pointees, hence the field projection); `inst.type` is set to the pointee type explicitly because `fromSsa` derives it from `source_inst.type` (`:2663`); `SsaEffect` maps to typed `Effect` bits and `may_trap`, except `Alloca`: it emits a `StackAddr` whose typed effect is `None` (`src/ssa/typed.cpp:111-161`), so `Allocate` is never set on it (see the effect table); slot `byte_size`/`alignment` equal the typed layout (V10) so M8 extents match. Memory-free programs keep the existing mapping byte-for-byte |
| Optimizer (`src/ssa/opt.cpp`) | case (a): 1 analysis + 6 transformations (§5); case (b): 1 analysis + 2 transformations; **GVN skips Alloca, Load and Store** (its key has no slot/memory version, `:1024-1078`); **DCE**: roots are calls, may-trap instructions, terminator values and **stores** (marking address+value); loads are removable when unused (reads unobservable); **allocas are never erased** (an alloca owns its slot and the zero-initialisation store; erasing it would leave `Address` values without an alloca, which V9 rejects); inlining refuses slot-bearing callees and copies `value_class`; printer gains arms for the three kinds including `effects/slot/address/offset/width` (`:2149-2161`). Dump output for memory-free programs keeps its current text, but the pipeline grows, so the pinned stage counts and the dump-contract rows in `reports/m10/checks.tsv:46` are regenerated as part of the gate work — no "unchanged dump" claim |
| Pass manager (`include/langc/ssa/opt.h`) | alias/slot facts with explicit invalidation after every memory-changing stage (03 §2.3) |
| LLVM backend (`src/llvm/llvm_ir.cpp:95-115`) | typed `alloca <slotType>` with `align slot.alignment` (scalar slots use the element type, aggregate slots a literal struct), one `store <slotType> zeroinitializer` per alloca, field-index GEPs for aggregate accesses, typed load/store (`Bool` slots use `i1` directly, a documented deviation from the `i8`+`trunc`/`zext` sketch), one typed zero store per slot at entry (kept at `-O0`), aggregate slots accessed at field offsets with the field's type/align |
| Existing tests/gates | all manual builders migrated to `newValue`/`effectsFor(program, inst)` (`ssa_opt_test.cpp:27-90`, `ssa_test.cpp:41-165`, `ssa_ir_test.cpp:733-787`). The six negatives in `ssa_test.cpp` currently only assert that *something* threw; they must be strengthened to assert their named diagnostic, otherwise they cannot show the intended rule fired — that strengthening is part of the deliverable, not a claim about the current tests; per-level equality with `578c1ae` artifacts; gate gains M10b rows |
| Typed IR / M8 verifier internals | `typed_ir.h`/`provenance.cpp` unchanged; projection builds the typed aggregate/pointer types from `SsaSlot`/`SsaAggregate`; M8 extent protection holds because slot size == typed layout (asserted) |
| M11 | slot/aggregate/address model is the frame model M11 inherits (`alloca` → frame slot, `load`/`store` → mov); descriptor/fatref bundles remain M11 work; no pointer-in-memory is promised |

## 4. Testability split

Source types are scalar-only (`include/langc/sema/hir.h:12`); `while` is lexed
(`src/frontend/lexer.cpp:103`) but rejected at `src/ssa/ssa.cpp:53`; `tests/m4/corpus/` has 9 scalar
programs without loops, aggregates or pointers.

| Requirement | Evidence |
| --- | --- |
| 1 analysis + 6 transformations (case a) / 1 + 2 (case b); V1–V11; typed projection | IR fixtures + mutation pins |
| execution correctness | IR fixtures → LLVM → run, comparing exit status **and** stdout at O0/O1/O2 |
| per-pass before/after | `opt::PassStats` per stage, IR bytes, per-pass `--dump-passes` deltas |
| runtime timings | footnote only, not evidence (pinned `clang++ -O0`); per owner 2026-11-22 |
| source-level memory workload | impossible without new source types and loop lowering — separate milestone |

## 5. Passes

### 5.1 Alias analysis (`m10b.alias.1`, analysis, no rewrite)

| Case | Result |
| --- | --- |
| different slots | NoAlias |
| same slot, disjoint byte ranges | NoAlias |
| same slot, partial overlap | MayAlias |
| same slot, same range and width | MustAlias |
| same slot, overlapping, different widths | MayAlias |
| anything unproven | MayAlias (conservative default) |

Extents come from `SsaSlot.byte_size`, which equals the typed layout (V10), so M8 extent rules carry
over; there is no unknown provenance to promote because addresses only arise from `alloca` (§2.2.3).
TRACEABILITY entry criteria 2 and 3 are answered by this and V10 (row added in §7.6).

### 5.2 Transformations

Each: isolated test, correctness argument, per-pass before/after counts, mutation pin, limitations.

1. `sroa` (`m10b.sroa.1`): split an aggregate slot by its layout into per-field scalar slots; refuses
   partial/overlapping/unknown layouts; **preserves initialization, aliasing and address observability**
   (03 `:285`, `:315`), i.e. every field keeps the zero/previous value and address identity stays
   unobservable;
   then fields may be promoted by `slot-promote`.
2. `slot-promote` (`m10b.promote.1`, mem2reg, **scalar slots only**, per 03 `:314`): promote slots whose
   accesses are all full-width, offset-0 and slot-local; dominance-frontier phi insertion; the entry edge
   materialises the zero initial value; the slot is removed. **Included in O1** as 03 `:298` requires; it
   is a no-op for memory-free programs so O1 output stays baseline-equal.
3. `store-forward` (`m10b.sf.1`): a load whose address is a dominating store of the same range, with no
   intervening aliasing store or call, becomes a value use.
4. `load-cse` (`m10b.lcse.1`): dominator-scoped redundant-load elimination keyed on (slot, offset, width)
   with alias checks and a **call barrier** (a call is Read+Write per 03 `:206-207`).
5. `dse` (`m10b.dse.1`): a store overwritten before any aliasing read and before any call is removed.
6. `load-licm` (`m10b.licm.2`): hoist a load out of a loop only when the loop has **no aliasing store and
   no call**; runs **after** `loop-canonicalize` so a preheader exists, and refreshes alias facts first.

Pipeline, stated as exact stage lists (the current M10a lists are
`src/ssa/opt.cpp:2227-2256`: O1 = `sccp, constant-fold, instruction-combine, cfg-prune, cfg-merge, gvn,
dce, cfg-prune-final`; O2 = `sccp, constant-fold, instruction-combine, cfg-prune, cfg-merge,
loop-canonicalize, licm, iv-simplify, strength-reduce, gvn, adce, dce, cfg-merge, inline, sccp,
constant-fold, cfg-prune, cfg-prune-final`, 18 stages, pinned at `reports/m10/checks.tsv:46`):

- **O1 (9 stages)**: `slot-promote`, `sccp`, `constant-fold`, `instruction-combine`, `cfg-prune`,
  `cfg-merge`, `gvn`, `dce`, `cfg-prune-final`.
- **O2 (24 stages)**: `sroa`, `slot-promote`, `store-forward`, `load-cse`, `dse`, `sccp`,
  `constant-fold`, `instruction-combine`, `cfg-prune`, `cfg-merge`, `loop-canonicalize`, `licm`,
  `iv-simplify`, `strength-reduce`, `load-licm`, `gvn`, `adce`, `dce`, `cfg-merge`, `inline`, `sccp`,
  `constant-fold`, `cfg-prune`, `cfg-prune-final` (24 stages: the 18 M10a stages in their M10a
  positions plus 6 new ones: `sroa`, `slot-promote`, `store-forward`, `load-cse`, `dse`, `load-licm`).
  **Implementation note (review round 8, `M10B-m5`)**: the design list also carried an `alias`
  stage after `slot-promote`, and the executed list drops it (that is the whole 25 vs 24 delta).
  The alias answer is a stateless O(1) query, so that stage computed and discarded its results;
  the four memory rewrites now call `aliasOf` directly. Emitted IR is unchanged (48/48 byte
  equality). See `reports/m10b/FIXES_CODE_ROUND_8.md`.
- Contract rows (case (a); case (b) has no `m10b.alias.1` stage row because `contract()` is only
  consulted per pipeline stage, `src/ssa/opt.cpp:2267`): `m10b.sroa.1`, `m10b.promote.1`,
  `m10b.alias.1`, `m10b.sf.1`, `m10b.lcse.1`,
  `m10b.dse.1`, `m10b.licm.2` (the last one must be added next to `m10a` `m10.licm.1`, with distinct
  name/version so `contract()` never throws). `slot-promote` performs its own slot-local validation, so
  the `alias` stage is not a precondition for it and appears after it. In case (a) it serves the four
  memory rewrites and is refreshed after every memory-changing stage, with `load-licm` refreshing it
  before it runs. In case (b) of §9.3 the `alias` stage is **not** in the O2 list (20 stages): the
  analysis is still delivered, with its §6 fixtures and mutation pin, as the analysis the deferred
  rewrites and M11 consume — it has no in-pipeline consumer there and the pipeline does not pretend
  otherwise.
  `load-licm` follows `loop-canonicalize` (and `licm`) so a preheader exists. The stated counts (O1 9,
  O2 24) and the regenerated `;; after` pin must match `--dump-passes` exactly. In case (b) of §9.3 the
  O2 list reduces by the four deferred stages plus the `alias` stage for which no consumer remains
  (20 stages) and O1 is unchanged (9). DCE never erases an alloca (its roots are calls, may-trap
  instructions, terminator values and stores, and an alloca owns its slot plus the zero-initialisation
  store); SROA creates one slot per aggregate field unconditionally, so a field that is never accessed keeps
  an alloca and its zero store — dead but harmless, and not removed by any later stage. This is the
  post-pipeline shape of §6, not a mid-pipeline verifier rule.

Justification (gate "no pass ships solely for checklist completeness"): promotion and SROA remove the
slots any slot-emitting lowering introduces; alias analysis is the safety precondition for every memory
rewrite; forwarding/load-CSE/DSE/load-LICM are the memory analogues of the accepted fold/CSE/DCE/LICM and
are what make the substrate pay off once lowering emits slots. They are implemented now because the
substrate is a dependency of every later memory feature; the source cannot emit slots yet (§4). If the
owner prefers, the four memory transformations can be deferred and §5.2, §7.3, §7.6 and the deliverable count shrink accordingly (§9.3, case b).

## 6. Tests and evidence

- positive fixture per transformation with its mutation pin; negative fixture per V-rule; a
  declared-call fixture: only bits the conservative four do not already imply are observable, so the
  fixture is a `noreturn` declaration that adds `NoReturn`, and the mutant is a callee with **no**
  declaration, rejected by V1 (a `readonly` declaration or one missing `MayTrap` changes nothing because
  §2.1 makes the four bits a superset); two V9 position-clause fixtures (an address passed
  as a call argument, an address as a phi operand), each rejected by V9 and not by a later typed check;
- alias analysis evidence, one test per §5.1 row, as **analysis-level unit tests over hand-built
  `(slot, offset, width)` operand pairs** (the same seam the pass unit tests use to hand-build
  `SsaFunction`); rows 3, 5 and 6 cannot arise on verified IR because V4/V6/V10/V11 admit only identical
  ranges or disjoint fields, so their tests are explicitly defensive seams for M11's richer address
  forms and the `alias default` mutant injects a synthetic unproven pair. No pipeline fixture is claimed
  for them, and §9.3 reason 3 is worded to match this;
- mutation harness `reports/m10b/mutations.sh` (one mutant per guard: V2 (aggregate-id range/uniqueness
  and slot consistency), V3, V4 (address binding), V5, V6, V7, V8 (load/store typing), V9 class closure,
  V9 position clause, V10, V11,
  zero-init, GVN skip, DCE store root, inline `value_class` copy, inline slot refusal, alias default,
  typed mapping, printer arms, and the four memory-writer barriers of store-forward/load-CSE/DSE/
  load-licm). A guard whose input V8 makes unrepresentable is not kept as a branch: round 10 deleted
  DSE's load barrier for that reason (`reports/m10b/FIXES_CODE_ROUND_10.md`);
- randomized generator extended with slots/loads/stores (200 seeds) — **delivered in round 8 as
  `testRandomizedMemoryInvariants`** (`assert(!generated.slots.empty())` plus at least one load,
  one store and one access per slot); invariants after each pass:
  `verify` (V1–V11), `value_class` size, slot/aggregate ids valid, and after the final stage every
  `Alloca`'s slot id still inside `slots` (`compactValues` renumbers slots, so a stale id would be
  a miscompile). The test **asserts** rather than claims slot/load/store deltas: across the 200
  seeds at least one seed must lose a slot, one a load and one a store, and one canonical-loop seed
  must have its invariant load hoisted into the preheader. Detection limit (review round 10,
  `M10b-R10-m2`): with a single pass disabled, only `slot-promote` (which drives all three drop
  counters) and `load-licm` (the loop seed) change this test's verdict; `sroa`, `store-forward`,
  `load-cse` and `dse` are pinned by their fixtures and `disable_pass` mutants instead. A zero-use alloca is *not* an invariant: PROPOSAL §6 (aggregate fields) and §7 record
  that a never-accessed field keeps its alloca and zero store, since slot pruning is deferred;
- differential: IR fixtures → LLVM → run at O0/O1/O2, equal exit status and stdout;
- level artifacts: capture O0/O1/O2 of the 16 workloads at `578c1ae`, require per-level byte equality;
- measurements: `reports/m10b/measure_opt.sh` (per-stage instruction counts + IR bytes; runtime footnote).

## 7. Acceptance criteria

1. Independent reviewer PASS on the frozen diff after the normal fix loop (AGENTS.md).
2. Every V1–V11 class rejected with a pinned fixture carrying its named diagnostic. V2 has four named
   fixtures: duplicate aggregate id, out-of-range aggregate id, scalar slot carrying an `aggregate` id,
   aggregate slot without one. V9 has an unused Address-class `ConstInt` and an Address parameter for the
   closure clause, plus the two §6 position-clause fixtures (address as call argument, address as phi
   operand), so §7.2 covers every V9 fixture §6 promises. The six `ssa_test.cpp` negatives are
   strengthened to their named rules; typed projection maps all three kinds and a
   `Load`→`Iconst`/dropped-offset mutation is caught; a `byte_size=8`/`off=4` scalar slot is rejected by
   V6 (scalar slots are exactly one element) and a non-canonical padded aggregate by V10.
3. Each transformation: isolated test, correctness argument in `reports/m10b/M10B_IMPLEMENTATION.md`,
   per-pass before/after counts, mutation pin, explicit limitations. The alias analysis is gated the same
   way (§6 fixtures per §5.1 row plus the `alias default` mutant), and in case (b) that analysis evidence
   is the counted deliverable.
4. Per-level byte equality with `578c1ae` artifacts for the 16 workloads; memory-fixture differential
   equal (status and stdout) at O0/O1/O2; `git diff --cached --check` clean.
5. Gate: 0 failing checks, 9 configurations × (20 + new) tests, measurements reproducible from `578c1ae`.
6. `reports/m10/TRACEABILITY.md` updated with the criterion-2/3 mapping. Case (a): closed = slots,
   SROA, **slot promotion**, alias analysis and the four memory transforms; case (b): closed = slots,
   SROA, slot promotion, alias analysis, with the four transforms listed as remaining. In both cases
   remaining = ADCE control dependence (row referencing 03 `:312` and the §9.5 decision ID), the case-(b)
   `03:299` narrowing (§9.5) when that case applies,
   fatref/descriptor lowering, pointer-in-memory, dynamic indexing, source types.
7. `research/DECISION_LOG.md` D08 (IR amendment, no-escape model, zero-init, per-level evidence basis,
   the §9.5 ADCE outcome, inline-slot refusal) and a ledger entry; commit only after PASS. Deliverable
   count: case (a) 1 analysis (alias) + 6 transformations (SROA, slot promotion, store-forward,
   load-cse, dse, load-licm); case (b) 1 analysis (alias, evidenced by analysis-level tests for the §5.1
   rows — including the defensive ambiguity cases whose default is `MayAlias` — and the `alias default`
   mutation pin) + 2 transformations (SROA, slot promotion).

## 8. Risks and limitations

- ADCE stays partial (dead-diamond only; stores in dead arms preserved by `pureNonTrapping`): either an
  accepted deviation recorded in §7.6 and §9.5, or in scope if the owner requires it there; never claimed
  as complete while partial.
- No interprocedural memory and no slot-bearing inlining; deliberate limits, not completion claims.
- Zero-initialized slots make promotion/differential deterministic; stated in the IR contract.
- `value_class`/`effects`/`call_effects` are consistency-risky parallel data: centralised factories +
  verifier equality + mutation pins; a full SSA type system is out of scope for M10b.
- Rejected: pointer values/arithmetic/dynamic GEP (needs M8 provenance in the optimized IR); lowering the
  typed IR (reopens D01/D04); source-type expansion first (separate milestone); GVN with memory versions
  (duplicates alias logic in a pass that must stay scalar-redoable); cloning slots in inline (C4).

## 9. Owner decisions

Decisions 1–3 and 5 are independent; 4 and 6 are derived from them and recorded for completeness.

1. **IR amendment**: approve §2 (scalar and aggregate slots, address tokens, explicit effects, zero-init,
   no escape channel) as an addition to the optimized SSA; specs unmodified.
2. **Evidence basis**: accept IR-level fixtures and IR-level before/after measurements as the evidence for
   these passes (source cannot emit slots; owner 2026-11-22 already accepted this basis for loops/inlining).
3. **Gate sentence** `08:76-80` "No pass ships solely for checklist completeness": (a) accept the §5.2
   justification for shipping the substrate plus the four transformations now, or (b) defer those four;
   case (b) consistently reduces §3 (optimizer row), §4 (testability row), §5.2 (20 stages, no
   `m10b.alias.1` stage row), §7.3, §7.6 and the deliverable count to 1 analysis (alias) + 2
   transformations (SROA, slot-promote), and removes their gate rows. In case (b) the alias **stage**
   leaves the pipeline (20 stages, §5.2) while the **analysis** is still delivered for three stated
   reasons: `SCOPE.md:414`/`08:78` name conservative alias analysis as an M10
   requirement; it is the analysis the deferred memory rewrites and the M11 backend must consume; and it
   carries its own evidence (analysis-level tests per §5.1 row, including the defensive ambiguity/default
   cases that M11's address forms will reach, and the `alias default` mutation pin), so it is not a pass
   shipped for a checklist. Case (b) narrows `03:299` ("O2 …
   conservative memory optimization") to the two admitted transformations (SROA and promotion, which are
   themselves memory optimizations, 03 `:285`, `:298`, `:314-315`); that narrowing is recorded
   unconditionally as a second accepted deviation in §9.5 and listed in §7.6.
4. *(derived from 1–3)* **Deliverable list**: case (a) 1 analysis + 6 transformations, case (b) 1
   analysis + 2 transformations, plus the verifier/typed-projection/backend work; O1 promotion is
   **conformance to 03:298**, not a choice.
5. **ADCE deviation**: approve recording ADCE (03:312 control-dependence form) as partial/accepted
   deviation for M10 completion, or require it in M10b (which would add scope). Under case (b) the same
   record also carries the unconditional deviation across `03:299` ("O2 … conservative memory
   optimization"), narrowed to SROA and promotion.
6. *(derived from 5)* **Completion definition**: if 5 is approved, M10 is complete when M10a + M10b pass their gates with the
   documented limitations; otherwise M10 remains open on ADCE. Fatref/descriptor memory stays M11 work.

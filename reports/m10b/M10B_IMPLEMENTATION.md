# M10b implementation record

Design: `reports/m10b/PROPOSAL.md` revision 10 (owner-approved 2026-11-23, decision m03767).
Base commit: `578c1ae` (M10a accepted). Work is uncommitted until the independent review passes.

## 1. IR amendment

`include/langc/ssa/ssa.h` gains the approved substrate:

| Item | Content |
| --- | --- |
| `SsaValueClass` | `Scalar`, `Address` — one entry per value in `SsaFunction::value_class` |
| `SsaEffect` | bits `None=0, ReadMemory=1, WriteMemory=2, Allocate=4, Free=8, MayTrap=16, NoReturn=32, UnknownExternal=64`; `hasEffect` |
| `SsaField` | `offset`, `byte_size`, `type` |
| `SsaAggregate` | `id`, `byte_size`, `alignment`, `fields` |
| `SsaSlot` | `id`, `byte_size`, `alignment`, `element`, `aggregate` (`kNoValue` = scalar slot) |
| `SsaInst` | new kinds `Alloca`, `Load`, `Store`; fields `effects`, `slot`, `address`, `offset`, `width` (Store's value is `lhs`) |
| `SsaFunction` | `value_class`, `slots`, `aggregates` |
| `SsaProgram` | `call_effects` (`SsaFunctionEffects{function, effects}`) |
| factories | `newValue(SsaFunction&, TypeKind, SsaValueClass)`, `effectsFor(const SsaProgram&, const SsaInst&)` |

Semantics: `alloca` only in the entry block, one per slot, slots zero-initialized (the LLVM backend emits one `store <slot type> zeroinitializer` per alloca, so an unwritten slot is never `undef`), addresses never leave the function (no address parameter, call argument, return, phi, branch condition or scalar use), `load`/`store` never trap, scalar slots are exactly one element wide (`byte_size == alignment == width(element)`), aggregate accesses are field-exact.

## 2. Verifier (V1–V11)

`src/ssa/ssa.cpp` enforces one rule per row of `reports/m10b/PROPOSAL.md` §2, each with its own
diagnostic:

- V1 metadata: `value_class.size() == values.size()`, every class and effect in range, per-instruction
  `effects == effectsFor(program, inst)`, and the program-wide `call_effects` table unique and in
  range. Diagnostics `SSA instruction effect declaration mismatch in <fn>, <kind>: declared … expected …`,
  `SSA effect declaration function out of range`, `SSA duplicate effect declaration`;
- V2 alloca shape and slot identity: entry block only, result required, result class `Address`, slot in
  range, one alloca per slot (`SSA duplicate alloca for slot`, `SSA slot has no alloca`), aggregate id
  unique and in range, scalar slot element in `{I32, Bool}`;
- V3 access dominance: `load`/`store` address defined and dominating, via `require_defined`, whose
  failures are `SSA use of undefined value`, `SSA value used outside its dominator` and `SSA use
  before definition in block`;
- V4 binding: the address operand is exactly an `Alloca` destination and the access slot equals that
  alloca's slot (`SSA memory access address is not an alloca`, `SSA memory access slot mismatch`);
- V5 bounds: `offset + width <= slot.byte_size`, overflow-checked (`SSA memory access out of bounds`);
- V6 width and offset: power of two; scalar slot exactly `offset 0 == byte_size == alignment ==
  width(element)` (`SSA scalar access must cover the whole slot`); aggregate slot `offset ==
  field.offset` and `width == field.byte_size` for one field;
- V7 domain: aggregate field types and scalar slot elements are `{I32, Bool}` only, so no zero-width
  `Unit`/`Never`/`Error` (native `bool` alone is rejected: `SSA scalar slot element has no width`);
- V8 load/store typing: load has a result of the accessed element type, store has no result, its value
  is a scalar of that type and is not an address (`SSA load result type mismatch`, `SSA store value type
  mismatch`);
- V9 class closure and use positions: an `Address` value is exactly an alloca destination and nothing
  else; no address as phi operand/result, scalar operand, call argument, store value, return value or
  branch condition (`SSA address values must be alloca results`, ….);
- V10 canonical aggregate layout: offsets by the alignment rule, ordered and non-overlapping fields,
  `field.byte_size == width(field.type)`, recomputed `byte_size`/`alignment`, and the slot's copy of
  them equal to the aggregate's. Diagnostics `SSA aggregate layout is not canonical`,
  `SSA slot aggregate layout mismatch`;
- V11 exact-field access: an aggregate slot is only accessed through one whole canonical field, with
  field-crossing and partial-field accesses rejected (`SSA aggregate access is not an exact field`).

Calls additionally need `SSA call to unknown function` and `SSA call to <callee> has no effect
declaration` at the call site, and the table itself is checked once in `verify` (unique, in range);
a function that is never called may therefore have no entry.

## 3. Typed projection and backend

- `src/ssa/typed.cpp`: `Alloca` → `StackAddr` (`allocation = slot.id`, mutable pointer); `Load`/`Store` → optional `FieldAddr` for aggregate fields, then typed `Load`/`Store` with `ReadMemory`/`WriteMemory`. Typed aggregate types are `"ssa.aggregate.<id>"`, so M8 provenance/extent rules apply unchanged.
- `src/llvm/llvm_ir.cpp`: slots become `alloca` of the scalar or literal struct type with the declared alignment; scalar accesses use `load`/`store ... align <width>`; aggregate accesses use `getelementptr ... i32 0, i32 <field>` plus a field-sized load/store.

## 4. Transformations

| Pass | Contract | Level | Rule |
| --- | --- | --- | --- |
| `sroa` | `m10b.sroa.1` | O2 | aggregate slot with ≥2 fields and one alloca → one scalar slot+alloca per field; accesses rewritten to `offset 0`, field width |
| `slot-promote` | `m10b.promote.1` | O1 | exactly one store per slot, at least one load, store dominates every load → loads replaced by the stored value, loads/store/alloca erased, values compacted |
| `alias` | `m10b.alias.1` | analysis, not a stage | answers `NoAlias` for different slots and for one slot with disjoint byte ranges, `MustAlias` for one slot with the same range and width, `MayAlias` for partial overlaps, width mismatches and anything unproven; `aliasOf` (`src/ssa/opt.cpp`) is called directly by `store-forward`, `load-cse`, `dse` and `load-licm`, so a wrong answer changes a transformation. No `alias` stage exists in either pipeline: the query is O(1) and stateless, so a stage could only compute it and discard the answer |
| `store-forward` | `m10b.sf.1` | O2 | same-block load with an identical dominating store, no intervening call/aliasing write → load replaced |
| `load-cse` | `m10b.lcse.1` | O2 | same-block second load of the same address with no intervening writer → replaced |
| `dse` | `m10b.dse.1` | O2 | identical later store in the same block, no intervening memory writer → earlier store erased; the stage relies on `store-forward` having run earlier in the O2 pipeline (`load-cse` sits between them and only removes loads), which is what makes a load between the two stores impossible |
| `load-licm` | `m10b.licm.2` | O2 | load in a natural loop with no store to its address and no memory-writing call in the loop → moved to the preheader |

Supporting changes: DCE roots stores as well as traps/calls/terminators and marks `address`; GVN skips `Alloca`, `Load`, `Store`; inlining refuses slot-bearing callees (a slot is zero-initialized per call and lives in the callee entry block); `naturalLoops` only adds nodes the header dominates; `compactValues` renumbers values after removals because V5 ties `Address` values to `Alloca` results.

Pipelines: O1 = `slot-promote, sccp, constant-fold, instruction-combine, cfg-prune, cfg-merge, gvn, dce, cfg-prune-final` (9 stages, `reports/m10b/checks.tsv` row `opt-dump-contract-o1`). O2 = `sroa, slot-promote, store-forward, load-cse, dse, sccp, constant-fold, instruction-combine, cfg-prune, cfg-merge, loop-canonicalize, licm, iv-simplify, strength-reduce, load-licm, gvn, adce, dce, cfg-merge, inline, sccp, constant-fold, cfg-prune, cfg-prune-final` (24 stages, row `opt-dump-contract-o2`). Contract table: 21 entries, all `tests` names resolve to real test functions.

## 5. Correctness evidence

- Unit suite `langc_ssa_opt_tests`: every registered test green under debug, release, ASan, UBSan and ASan+UBSan. The gate row `ssa-opt-test-registration` extracts the `run("name", …)` names and the `void test…` definitions, requires unique registrations and an exact name-set match, so a dropped or duplicated registration fails even when the counts match.
- Randomized structural coverage of the memory substrate: `testRandomizedMemoryInvariants`
  (200 seeds, `tests/unit/ssa_opt_test.cpp`) extends the diamond-chain generator with one i32
  slot, one bool slot and one two-field aggregate slot, plus field-exact loads and stores, appends
  one fixed canonical loop whose invariant load must be hoisted, and runs the full O2 pipeline with
  a verifier run after every stage. It asserts the program has at least one slot
  (`assert(!generated.slots.empty())`), at least one load and one store, that every slot is
  accessed, that after the final stage every `Alloca` still carries an in-range slot id, and that
  across the 200 seeds slots, loads and stores each drop at least once, so a generator or pipeline
  that stops touching memory fails the suite (review rounds 8 `M10B-M1` and 9 `M10B-R9-2`). The
  loop seed is the `load-licm` discriminator: with `loadLicm` returning early the test aborts with
  `memory iteration 0: loop load not hoisted`. Limits: the randomized half emits no calls (the
  memory-writer barriers of store-forward/load-CSE/DSE/load-licm are fixture-only: round 10 added
  `testLoadCseRespectsCall`, `testDeadStoreRespectsCall`, `testLoadLicmRespectsStore` and
  `testLoadLicmRespectsCall` plus the mutants `load-cse-call-barrier`, `store-forward-barrier`,
  `dse-call-barrier`, `load-licm-call-sentinel` and `load-licm-store-barrier`), and with a single
  memory pass disabled only `slot-promote` and `load-licm` change this test's verdict. The test
  does not execute the IR; the loop half is a fixed program, not a generated one.
- Mutation harness `reports/m10b/mutations.sh`: 47 mutants, every one killed — six `disable_pass` entries (slot-promote, store-forward, load-cse, dse, sroa, load-licm), seventeen `disable_check` rule mutants (including class closure and the address-in-phi position clause) and twenty-four `run_mutant` rewrites (the alias must-alias fold and its `MayAlias` default, store root, inline slot refusal, typed store projection, Bool-slot typing, SCCP memory lattice, GVN memory skip, inline class copy, printer slot text, the two call-effect throws (unknown function, absent declaration)). Log: `reports/m10b/mutations.log` (each entry names the failing assertion). The gate row `mutation-count` compares the harness's labels both ways *and* against the fixed list `reports/m10b/mutation-labels.txt`, so deleting a mutant fails the gate instead of silently shrinking both sides.
- Per-level byte equality against `578c1ae`: `reports/m10b/byte_equality.tsv` — 16 workloads × O0/O1/O2, 48/48 identical LLVM IR (no source program uses slots, so the amendment is inert for the existing corpus).
- Differential: `reports/m10b/opt_differential.sh` builds and runs all 16 workloads at O0/O1/O2; every exit status agrees (trap programs 132, `-5` return 251, normal exits).

## 6. Measurements (IR bytes and executable bytes)

`reports/m10b/opt_vs_baseline_578c1ae.tsv`, clang 19.1.7 release build, backend step `clang++ -O0`, 16 workloads, columns `ir_o{0,1,2}`, `exe_o{0,1,2}` (bytes), `run_o{0,1,2}` (ms, best of five), `status_o{0,1,2}`.

| workload | ir O0 | ir O1 | ir O2 | exe O0 | exe O1 | exe O2 |
| --- | --- | --- | --- | --- | --- | --- |
| bool_if | 531 | 355 | 355 | 15904 | 15904 | 15904 |
| divzero | 429 | 429 | 429 | 16232 | 16232 | 16232 |
| factorial | 824 | 824 | 824 | 16264 | 16264 | 16264 |
| neg_expr | 473 | 356 | 356 | 16232 | 15904 | 15904 |
| neg_literal | 399 | 356 | 356 | 16232 | 15904 | 15904 |
| neg_local | 399 | 356 | 356 | 16232 | 15904 | 15904 |
| overflow | 438 | 438 | 438 | 16232 | 16232 | 16232 |
| unary_min_trap | 409 | 409 | 409 | 16232 | 16232 | 16232 |
| unit | 332 | 332 | 332 | 15904 | 15904 | 15904 |
| const_branch | 578 | 356 | 356 | 15904 | 15904 | 15904 |
| dead_overflow | 459 | 459 | 459 | 16232 | 16232 | 16232 |
| dead_trap | 450 | 429 | 429 | 16232 | 16232 | 16232 |
| double_neg | 549 | 549 | 599 | 16264 | 16264 | 16264 |
| dup_expr | 783 | 741 | 827 | 16264 | 16264 | 16264 |
| fold_chain | 898 | 356 | 356 | 16232 | 15904 | 15904 |
| inline_phi | 842 | 842 | 842 | 16296 | 16296 | 16296 |

Interpretation: O0 executable size differs from O1/O2 on `neg_expr`, `neg_literal`, `neg_local` and `fold_chain` (16232 → 15904), because fewer instructions survive; O1 and O2 executables are equal in every row. O2 is never worse than O1 in IR bytes except the two known inlining growths (`double_neg` 549→599, `dup_expr` 741→827) inherited from M10a. No runtime claim is made: the corpus is start-up dominated, the backend runs at `clang++ -O0`, and a `-O0` link step cannot show optimizer gains.

## 7. Limits and deviations

- ADCE remains the control-dependence implementation accepted in M10a (owner-approved deviation); it is not full control-dependence ADCE over memory effects.
- No source-language program uses slots today (the language has no addressable memory syntax), so slot/SROA/alias evidence is IR-level only; byte equality proves the amendment changes nothing for existing sources.
- Alias analysis is deliberately conservative, with the five cases of `reports/m10b/PROPOSAL.md`
  §5.1: different slots and disjoint ranges of one slot do not alias, a partial overlap, a width
  mismatch or anything unproven may alias; only an identical range and width is a must-alias. The
  two `MayAlias` rows are exercised in unit tests over hand-built pairs, since verified IR cannot express them. The transformations consume it through `aliasOf` at every alias query; there is no alias pipeline stage, because a stateless O(1) query has nothing to memoize (an inert stage was removed in review round 8, `reports/m10b/FIXES_CODE_ROUND_8.md`).
- `load-licm` only hoists loads out of natural loops with a unique outside predecessor; trapping arithmetic is still never hoisted (unchanged from M10a).
- The typed projection is a translation, not a second optimizer: M8 provenance/extent checks run on the projected program and reject malformed memory IR.

MILESTONE: M10b-proposal
VERDICT: NEEDS_CHANGES
CRITICAL: 3  MAJOR: 9  MINOR: 5
FINDINGS: C2, C3, C4, N3, M7-AGG, M7-EFF, M4, N6, B1, V6, N7, T1, m1, m2, m3, m4, m5
EVIDENCE: `reports/m10b/PROPOSAL.md`; `reports/m10b/REVIEW_PROPOSAL_ROUND_1.md`; `src/driver/main.cpp:217-218`; `src/ssa/typed.cpp:111-130,1364-1368,1649-1696,1712-1733,2518-2531,2614-2618,2664`; `src/ssa/provenance.cpp:225-226,239-273,383-410,860-900`; `include/langc/ssa/typed_ir.h:255,267,322-335`; `include/langc/ssa/ssa.h:20-37`; `src/ssa/ssa.cpp:370-381,505-511`; `src/ssa/opt.cpp:445-460,916-1005,1024-1078,1160-1164,1767-1832,1834-1878,2149-2161,2210-2262`; `src/llvm/llvm_ir.cpp:95-115`; `tests/unit/ssa_opt_test.cpp:27-90,179-192`; `tests/m4/corpus/`; `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:199-207,281-289,298-312`; `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80`; `reports/m10/TRACEABILITY.md:8-12`; `reports/m10/M10_IMPLEMENTATION.md:85-89`; `reports/m10/test_counts.tsv`; `SCOPE.md:414-415`; `research/DECISION_LOG.md` D06; `PROJECT_LEDGER.md:201`; `git rev-parse HEAD` = `578c1ae2e359ecea3e21d21ee2c994c72f43ad3c`; `git status --porcelain` = `?? reports/m10b/` only.

ROUND-1 DISPOSITION: C1 PASS (no address reaches a callee, phi, memory, cast or branch; no pass is made impossible). C2 FAIL. M1 PASS. M2 PASS, except new m1. M3 PASS for Load/Store; new C3. M4 PARTIAL. M5 PASS. M6 PASS. M7 PARTIAL (M7-AGG, M7-EFF). M8 PASS (central `newValue`, size assert, inline copy). M9 PASS (per-level equality). N1 PASS. N2 PASS. N3 FAIL. N4 PARTIAL (m2). N5 PARTIAL (M4/N6). N6 FAIL. N7 FAIL. N8 PASS. N9 PARTIAL (B1/m3).

---

**C2 — CRITICAL — typed projection is not closed for the IR the proposal admits.**
Proposal: `reports/m10b/PROPOSAL.md:110-115`, with `:69-73` (nonzero offsets, aggregate slots), `:93-103` (V2–V12), `:113` backend.
Repository: `src/ssa/typed.cpp:1712-1721` requires Load’s operand to be a pointer to a non-aggregate scalar and `sameType(*inst.type, pointee)`; `:1722-1733` requires Store’s pointer and value to match exactly plus `require_write_place(0)`; `:1364-1368` requires `mutable_qualifier`. `:1665-1675` FieldAddr and `:1685-1696` PtrOffsetUnsafe exist, but the proposal never says to synthesize them. `:2614-2618` pre-populates `function.values` from `source.values`; `:2664` has no default. `src/ssa/provenance.cpp:239-273` scales PtrOffsetUnsafe by pointee layout but does not bound-check against `slot.byte_size`; there is no Load/Store extent check at `:383-410`.
Wrong/missing: The stated 1:1 mapping works only for offset-0, mutable, scalar slots. For admitted `off > 0`, an Alloca/Load/Store mapping silently drops `off` or needs a synthesized PtrOffsetUnsafe with `off/width`. For aggregate slots, typed Load/Store reject Aggregate pointees, so FieldAddr/PtrOffsetUnsafe and a typed Aggregate layout are required; line 110’s “address carries I32/Bool” cannot represent them. Store requires a mutable pointer, which line 110 does not require. Store/Alloca `inst.type` must be overridden to the pointee because `fromSsa` sets `inst.type = scalarFromSema(source_inst.type)` at `:2663`. `slot.byte_size` is not passed to typed provenance, so M8 extent rules are not preserved. “`typed_ir.h` and `provenance.cpp` unchanged” is therefore false for the admitted cases.
Correction: Specify the exact projection algorithm: Alloca dest → `Pointer<element, true>` (or aggregate); scalar offset → PtrOffsetUnsafe with byte/scale index; aggregate field → FieldAddr; Load dest type and Store `inst.type` exact; map `SsaEffect` to typed effects and `may_trap`; define aggregate layout equivalence and extent mapping.
Acceptance: IR fixtures with scalar `off=4`, mixed I32/Bool aggregate field, and Store through a const/mutable distinction pass `typed_ssa::fromSsa` + `verify` at O0/O1/O2; a mutation that drops offset or uses an immutable pointer is caught.

**C3 — CRITICAL — GVN will merge distinct Alloca addresses.**
Proposal: `reports/m10b/PROPOSAL.md:111` says “GVN skips Load and Store entirely”; it does not say Alloca is skipped. `:162-163` says load-cse is the only place loads are merged.
Repository: `src/ssa/opt.cpp:1024-1078`: the GVN key is `{kind, op, lhs, rhs, integer, boolean, cast_source, cast_target, type}`; the only skip is `inst.kind == Call || inst.dest == kNoValue` at `:1048`. An Alloca has `kind=Alloca`, default operands `0`, and `type=element`; a second same-typed Alloca in a dominated block gets the first as leader and `replaceAllUses` rewrites its dest.
Wrong/missing: Two distinct same-type slots merge, violating `m10b.alias.1` “different slots: NoAlias” (`PROPOSAL.md:141`) and corrupting SROA/promotion and store aliasing. This can pass verification and silently change memory behavior.
Correction: Skip Alloca in GVN together with Load/Store, or add `slot` to the key and include the address class; add a dedicated mutation.
Acceptance: Two same-type allocas remain distinct after O1/O2 GVN; removing the skip makes the mutation test fail; execution of a two-slot fixture is unchanged.

**C4 — CRITICAL — inlining a slot-bearing callee violates entry-alloca and per-call zero-init.**
Proposal: `reports/m10b/PROPOSAL.md:19` (slot cloning), `:111` (inlining clones slots), `:69-70` (alloca only entry, zero-init on function entry), V2 `:93`.
Repository: `src/ssa/opt.cpp:1834-1878` `inlineOneCall` remaps values, copies `callee.values` at `:1863`, and splices the single-block body into the caller block at `:1876`; the multi-block path clones blocks. There is no alloca hoisting and no zero-init store insertion.
Wrong/missing: A cloned Alloca appears in a non-entry block, so V2 rejects the program; if hoisted to caller entry, zero-init happens once per caller entry, not once per inline call. A callee with a slot called twice, or in a loop, observes stale memory; the spec’s “preserve local storage lifetime” is not met (`03_IR_AND_OPTIMIZATION_SPEC.md:288`).
Correction: Either forbid inlining when `callee.slots` is nonempty, or define per-inline-region entry and per-call zero stores and relax V2 accordingly; preserve lifetime.
Acceptance: Inline a slot-bearing callee called twice and in a loop; every call sees zero; V2 passes; execution equals the non-inlined program.

**N3 — MAJOR — pipeline order is still wrong for LICM and promotion.**
Proposal: `reports/m10b/PROPOSAL.md:175-177` places `load-licm` before the SCCP/loop stages and `alias` after `slot-promote`.
Repository: `src/ssa/opt.cpp:2210-2262` runs `loop-canonicalize` before `licm`; LICM requires a natural loop/preheader (`03_IR_AND_OPTIMIZATION_SPEC.md:287`). Running `load-licm` before loop canonicalization means no preheader for critical-entry loops, so the pass either cannot hoist or must create its own preheader. `slot-promote` needs slot-local/escape facts before it runs; the proposal does not state that it computes them, only that alias analysis follows it.
Correction: Run slot-local/escape validation before promotion; run `load-licm` after `loop-canonicalize` and after the alias facts it consumes; update the pass-manager dependencies and invalidation list.
Acceptance: Pipeline trace shows `load-licm` after `loop-canonicalize`; a critical-entry loop fixture hoists a load and executes correctly; artifacts remain per-level equal.

**M7-AGG — MAJOR — V7/V11 do not type aggregate fields or define `slot.element` for aggregates.**
Proposal: `reports/m10b/PROPOSAL.md:98` (V7 only slot element), `:102` (V11 offsets/sizes/non-overlap), `:40-41` (`SsaField.type`, `SsaSlot.element`/`aggregate`), `:154-156` (SROA/promotion).
Repository: `src/ssa/typed.cpp:1712-1733` accepts only scalar pointees; `:1665-1675` FieldAddr requires a typed Aggregate with exact field types. V11 never requires `field.byte_size == width(field.type)`, `field.offset % alignment == 0`, or `SsaAggregate` offsets to equal the typed layout. `slot.element` is undefined for aggregate slots, and `slot-promote` is not restricted to scalar slots even though `03_IR_AND_OPTIMIZATION_SPEC.md:289` says scalar slots.
Wrong/missing: A mixed I32/Bool aggregate with padding passes V11 but cannot be projected or SROA’d consistently; a field size/type mismatch can pass and produce wrong loads.
Correction: V7 must resolve the field at `off` and require `off == field.offset`, `width == field.byte_size == width(field.type)`, and Load/Store types exact; V11 must require non-overlap, ordered offsets, typed-layout equality, and valid alignment; restrict `slot-promote` to scalar slots, leaving aggregates to SROA.
Acceptance: Mixed-type aggregate with padding passes; a field-offset/size mismatch negative fixture is rejected; SROA and typed projection agree.

**M7-EFF — MAJOR — V9 effects are not constructible for existing IR and omit spec effects.**
Proposal: `reports/m10b/PROPOSAL.md:43` (only None/Read/Write/MayTrap), `:100` (V9), `:114` (“fixtures unaffected”).
Repository: `include/langc/ssa/ssa.h:21-37` has no `effects` field; `src/ssa/opt.cpp:445-460` derives MayTrap (Call and every Unary; Binary Add/Sub/Mul/Div/Rem); existing builders and `tests/unit/ssa_opt_test.cpp:27-90,179-192` construct instructions without effects. Spec `03_IR_AND_OPTIMIZATION_SPEC.md:199-205` requires Allocate/Free/NoReturn/UnknownExternal as well. V9 does not classify Alloca, and “Call: declared set” has no declaration storage.
Wrong/missing: V9 would reject existing trapping Unary/Binary unless every creation site sets MayTrap; the `SsaEffect` enum cannot express the spec’s full effect set; the “existing tests unaffected” claim is false if V9 runs on those fixtures.
Correction: Add a central effect derivation/factory (`effectsFor(kind, op)`), set Alloca explicitly, carry full spec bits or record the MVP subset as a deviation, and define how Call’s declared set is stored.
Acceptance: Existing unit tests pass V9; a mutant clearing MayTrap on Division is caught; an unknown-call fixture carries `UnknownExternal` or the documented subset.

**M4 — MAJOR — ADCE is omitted from the “gaps remaining” list, so “M10 complete” is not defensible.**
Proposal: `reports/m10b/PROPOSAL.md:205-207` lists gaps closed and remaining but omits ADCE; `:213-214` admits ADCE is only dead-diamond; `:236` asks approval of the ADCE limitation; `:238-239` says “M10 is complete”.
Repository: `03_IR_AND_OPTIMIZATION_SPEC.md:312` defines ADCE as DCE plus control-dependence marking from post-dominators; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80` requires ADCE. `reports/m10/TRACEABILITY.md:8-12` still has no ADCE row, and `src/ssa/opt.cpp:1767-1832` only handles a two-arm, phi-free, pure-instruction diamond.
Wrong/missing: The TRACEABILITY update in acceptance criterion 6 would list ADCE as closed or omit it, while §8 says it is partially unimplemented. “M10 complete after M10a+M10b” therefore claims deferred work as done unless the owner explicitly records ADCE as an accepted deviation.
Correction: Add an ADCE row to gaps remaining/owner-approved deviations, reference `03 §9`, and make §9.4 conditional: “M10 scope complete with owner-approved ADCE deviation; ADCE remains partial otherwise.”
Acceptance: TRACEABILITY names ADCE as partial with a decision ID; §9.4 no longer states unconditional completion; owner sign-off records the deviation.

**N6 — MAJOR — the four owner decisions are bundled and not minimal.**
Proposal: `reports/m10b/PROPOSAL.md:228-239`.
Repository/spec: §9.2 combines evidence basis, the 08:76-80 gate sentence, and an “implement now or defer four” alternative; §9.3 bundles the deliverable list, the ADCE limitation, and O1 promotion; O1 promotion is already required by `03_IR_AND_OPTIMIZATION_SPEC.md:298` and is not an owner choice; §9.4 restates the AGENTS.md review/commit process and the completion claim. Deferring the four memory transformations conflicts with §7.3’s six-transformation deliverable and §9.3’s exact list.
Wrong/missing: The owner cannot approve one item without the others; a normative requirement (O1 promotion) is presented as optional; the deferral branch has no corresponding reduced gate/acceptance criteria.
Correction: Split into: (1) IR amendment; (2a) evidence basis; (2b) gate sentence; (3a) deliverable list; (3b) ADCE deviation; (4) completion definition conditioned on 3b. Remove or mark O1 promotion as conformance to 03:298, and make the deferral option explicitly reduce §7.3 and §9.3.
Acceptance: Each decision maps 1:1 to a scope/gate item; no normative requirement is re-asked; the deferral branch has its own acceptance list.

**B1 — MAJOR — LLVM `alloca i32` assumes a 4-byte slot, but V5 allows larger.**
Proposal: `reports/m10b/PROPOSAL.md:113` emits `alloca i32` for every I32 slot and one zero-value store; V5 `:96` allows `off + width <= slot.byte_size` with no equality.
Repository: `src/llvm/llvm_ir.cpp:95-115` has no new memory arms today; `SsaSlot.byte_size`/`alignment` are the only size/alignment source. An I32 slot with `byte_size=8` and a store at `off=4` passes V5/V6 but overflows the 4-byte `alloca i32`. Aggregate slots have no `alloca` mapping at all; the zero store type/size and `align` are unstated.
Correction: Allocate `slot.byte_size` bytes (`alloca [N x i8]`/`alloca i8, i64 N`) with `align slot.alignment`, use byte GEP + typed load/store or aggregate layout, and emit a typed zero store/memset per slot.
Acceptance: A slot with `byte_size=8`, `off=4` executes correctly at O0/O1/O2; `llvm-as`/verifier accepts the output; Bool/aggregate alignment is correct.

**V6 — MAJOR — offset alignment is not checked.**
Proposal: `reports/m10b/PROPOSAL.md:97` requires only `off % width == 0` and `width <= slot.alignment`; `:113` uses a byte GEP and does not emit per-access alignment.
Repository: `03_IR_AND_OPTIMIZATION_SPEC.md:132-133` requires load/store alignment metadata; `src/ssa/typed.cpp:1712-1733` has no alignment field. With `slot.alignment=4`, `off=2`, `width=4`, V6 accepts (`2 % 4 == 0`, `4 <= 4`) but the address is 2-byte misaligned.
Wrong/missing: Misaligned loads/stores can trap or be undefined on the target; the verifier’s alignment promise is false.
Correction: Require `off % slot.alignment == 0` (or carry per-access alignment and emit it); add a misaligned negative fixture.
Acceptance: The `off=2, width=4, align=4` fixture is rejected or correctly emitted with explicit alignment; backend/verifier tests pass.

**N7 — MAJOR — TRACEABILITY criterion 2 is still not met: slot extents do not reach typed provenance.**
Proposal: `reports/m10b/PROPOSAL.md:148-150` says extents come from `SsaSlot.byte_size` and this answers criteria 2 and 3; `:110` says “slot `byte_size` covers it”.
Repository: `reports/m10/TRACEABILITY.md:11` states extents live only in the typed verifier (`GlobalSymbol::size`, stack object layout); `src/ssa/provenance.cpp:225-226` derives StackAddr origin from `layoutOf(pointee)`, and `:383-410` writes ranges using pointee size, with no `slot.byte_size` or Load/Store extent check. The typed projection has no slot table (`include/langc/ssa/typed_ir.h:322-335`).
Wrong/missing: A scalar slot with `byte_size=8` projects to `Pointer<I32>` (layout 4), so provenance’s extent is 4, not 8; criterion 2 (“extent and provenance rules preserved from M8”) is not preserved. Criterion 3 is answered by the alias table, but criterion 2 is not.
Correction: Either require scalar `slot.byte_size == width(element)` and aggregate layout equality, or project to a typed byte-array/aggregate carrying the full extent; add an explicit TRACEABILITY row and typed extent test.
Acceptance: A `byte_size=8`, `off=4` slot is either rejected or verified with extent 8; TRACEABILITY criterion 2 has a named row and test.

**T1 — MAJOR — “existing tests unaffected” is false for V1 and V9.**
Proposal: `reports/m10b/PROPOSAL.md:114` says `ssa_opt_test.cpp` fixtures are unaffected because they have no memory and `value_class` is empty.
Repository: `tests/unit/ssa_opt_test.cpp:27-90,179-192` builds `SsaFunction`/`SsaInst` manually and never sets `value_class` or `effects`. V1 (`:92`) requires `value_class.size() == values.size()`; an empty vector with nonempty values fails. V9 (`:100`) requires MayTrap on trapping Unary/Binary, but the helpers set no effects; `src/ssa/ssa.cpp:357-361` also only enumerates the old value-producing kinds.
Wrong/missing: The acceptance gate’s existing test suite is not actually unaffected; either V1/V9 must be relaxed for legacy fixtures or the helpers must be updated.
Correction: Update the test helper to use the new `newValue`/effect factory and assert the size; or make V1/V9 conditional only for a documented legacy mode, with a visible test change.
Acceptance: Full existing `ctest` passes with V1/V9 enabled; no silent waiver; the updated fixtures still test the same transformations.

**m1 — MINOR — V12 contradicts DCE’s unconditional Alloca root.**
Proposal: `reports/m10b/PROPOSAL.md:103` allows an Alloca result to be “removable by DCE”; `:111` says DCE roots every Alloca.
Repository: `src/ssa/opt.cpp:916-1005` currently roots may-trap/phi/terminator values; the proposal adds Alloca. If every Alloca is rooted, an unused Alloca is live forever and V12’s exception is unreachable; if DCE can remove it, the root statement is false.
Correction: Choose one: keep the Alloca root and require every slot to be accessed, or exclude unused allocas from the root and let DCE remove them.
Acceptance: An unused-slot fixture has a defined outcome and passes V12/DCE.

**m2 — MINOR — “SROA increases slot count” is not an invariant.**
Proposal: `reports/m10b/PROPOSAL.md:188` says randomized invariants include “SROA increases slot count”.
Repository: SROA (`:154-155`) refuses partial/overlapping/unknown layouts and has no effect on a slot with fewer than two fields. A no-op or refusal makes the count unchanged.
Correction: Change to “expected slot delta for the fixture” or assert non-decrease only when the fixture is eligible.
Acceptance: A no-op SROA fixture passes; an eligible multi-field fixture shows the expected increase.

**m3 — MINOR — printer output and load-cse call barrier are underspecified.**
Proposal: `reports/m10b/PROPOSAL.md:111` says the printer “gains arms” but does not define how `effects`, `slot`, `address`, `off`, and `width` are printed; `:162-163` defines load-cse without the “no call” condition used by store-forward/DSE.
Repository: `src/ssa/opt.cpp:2149-2161` prints only the six old kinds; `03_IR_AND_OPTIMIZATION_SPEC.md:206-207` makes calls Read|Write, so load-cse without a call barrier can merge across a call.
Correction: Specify the printer format (and whether memory-free output changes) and add the no-call/no-aliasing-store condition to load-cse.
Acceptance: A call-between-loads fixture is not merged; `--dump-passes` output is pinned.

**m4 — MINOR — V2/V4/V8 admit ill-typed Address/Store forms that typed projection rejects.**
Proposal: `reports/m10b/PROPOSAL.md:93-95` checks only class and slot existence; `:99` says Store value is “type-compatible with width”; V7 checks only `load.dest`.
Repository: `src/ssa/typed.cpp:1712-1733` requires `sameType` exactly and a mutable pointer; `:1364-1368` rejects const. V2 does not require `dest != kNoValue`, V4 does not require Address type == slot element, and V8 does not require Store value type == slot element.
Wrong/missing: An Address typed Unit, or an I32 value stored into a Bool slot with width 1, can pass the SSA verifier and fail only in typed projection.
Correction: V2 require Alloca dest non-null and type==slot.element/aggregate; V4 require address.type==slot.element; V8 require store value type==slot.element; V7 require Load dest non-null.
Acceptance: Negative fixtures Address-Unit and Store-I32-into-Bool are rejected; typed projection tests pass.

**m5 — MINOR — SROA initialization and scalar-only promotion are not stated.**
Proposal: `reports/m10b/PROPOSAL.md:154-156` describes SROA and slot promotion but does not say SROA preserves initialization or that slot promotion is scalar-only; SROA’s “fields that become single-use scalars go to SSA” is not a initialization-preservation rule.
Repository/spec: `03_IR_AND_OPTIMIZATION_SPEC.md:289` requires SROA to preserve initialization, aliasing, and address observability, and defines stack-slot promotion for scalar slots. The proposal’s slot promotion says “slots” and does not exclude aggregate slots.
Correction: State “SROA preserves the zero/previous initialization of every field” and restrict `slot-promote` to scalar slots; aggregates go through SROA.
Acceptance: A partially initialized aggregate fixture preserves values after SROA; an aggregate slot is not promoted directly.

No repository files were written or staged; HEAD remains `578c1ae` with only the untracked `reports/m10b/`.
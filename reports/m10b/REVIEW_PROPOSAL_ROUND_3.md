MILESTONE: M10b-proposal
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 6  MINOR: 4
FINDINGS: AGG-RULES (§2.3 V2/V4), AGG-LAYOUT (§2.2.2, §2.3 V6/V10), C2-EFFECT (§2.1, §3), EFF-CALL (§2.1, V1, §3), ADDR-BIND (§2.1, V2/V4/V9), DCE-SPEC (§2.3 V12, §3, §7.6), V12-PIPE (§2.3 V12, §5.2), T1-SCOPE (§2.1, §3, §7.5), DUMP-CONTRACT (§3, §5.2), FIELD-DOMAIN (§2.1, V10), OWNER-PROP (§9.3b, §9.4, §7.6), GATE-WORD (§7.5)
EVIDENCE: reports/m10b/PROPOSAL.md; reports/m10b/REVIEW_PROPOSAL_ROUND_1.md; reports/m10b/REVIEW_PROPOSAL_ROUND_2.md; src/ssa/typed.cpp:111-161,766-785,1364-1368,1649-1733,2518-2531,2615-2663,2763-2786; include/langc/ssa/typed_ir.h; include/langc/sema/hir.h:12; src/ssa/provenance.cpp:225-273,285,383-410,831-900; src/ssa/ssa.cpp:357-361,505-511; src/ssa/opt.cpp:25-155,445-460,916-1005,1024-1078,1767-1832,1834-1878,2149-2161,2210-2262,2278-2303; include/langc/ssa/opt.h:41; src/driver/main.cpp:217-218,364; src/llvm/llvm_ir.cpp:95-115; tests/unit/ssa_opt_test.cpp:27-90,179-209; tests/unit/ssa_test.cpp:41-165; tests/unit/ssa_ir_test.cpp:733-787; reports/m10/checks.tsv:46; reports/m10/test_counts.tsv; reports/m10/TRACEABILITY.md; reports/m10/M10_IMPLEMENTATION.md:85-89; research/DECISION_LOG.md D04/D06; PROJECT_LEDGER.md:201-206; SCOPE.md:414-415; spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:199-207,281-289,298,311-312; spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80; git HEAD 578c1ae, status only `?? reports/m10b/`

**CRITICAL — AGG-RULES (§2.1 `SsaSlot`/`SsaAggregate`, §2.3 V2/V4, §3 projection)**
- Evidence: `reports/m10b/PROPOSAL.md:39-45` defines `SsaSlot.element` as `sema::TypeKind` and `SsaSlot.aggregate` as a `uint32` aggregate id; V2 (`:93`) requires `dest.type == slot.element`; V4 (`:95`) requires `address.type == slot.element` for scalars and `== slot.aggregate` type for aggregates. `include/langc/sema/hir.h:12` is `enum class TypeKind : std::uint8_t { I32, Bool, Unit, Never, Error };` — there is no aggregate or pointer kind. `src/ssa/typed.cpp:2615-2618` builds `function.values` via `scalarFromSema`, and `:1665-1675` requires a typed `Aggregate` for `FieldAddr`.
- Wrong/missing: For aggregate slots V2 compares a `TypeKind` against an undefined `slot.element`; V4 compares `TypeKind` with `uint32` `slot.aggregate`; neither is expressible. No rule bounds `slot.aggregate`/`SsaAggregate.id` or requires id uniqueness. An aggregate `Alloca` therefore cannot satisfy V2/V4, so the aggregate half of the projection is unreachable.
- Correction: Define aggregate cases without sema type equality: V2 requires `dest.type` only for scalar slots; V4 requires `access.slot == address.alloca_slot` (or equivalent) and for aggregates `slot.aggregate < function.aggregates.size()` with `SsaAggregate.id` consistency; add a global aggregate-id uniqueness/range rule.
- Acceptance: a mixed `{I32, Bool, Bool}` aggregate fixture passes V1–V12 and typed `fromSsa` + `verify` at O0/O1/O2; a forged aggregate id and duplicate id are rejected.

**CRITICAL — AGG-LAYOUT (§2.2.2, §2.3 V6/V10, §3, §5.1)**
- Evidence: `src/ssa/provenance.cpp:831-900` builds natural typed layout: `{I32, Bool, Bool}` gets field offsets 0, 4, 5, size 8, align 4. V6 (`PROPOSAL.md:97`) requires `off % slot.alignment == 0`, so the canonical Bool field at offset 5 is rejected (5 % 4 ≠ 0). V10 (`:101`) requires the aggregate layout to equal the typed layout only “test-asserted equality”; `include/langc/ssa/typed_ir.h` `Type` carries `std::vector<Type> fields` but no explicit offsets, and `src/ssa/provenance.cpp:285` derives `FieldAddr` offsets from that typed layout.
- Wrong/missing: V6 over-restricts valid mixed aggregates; V10 is not enforced by the SSA verifier. A non-canonical `SsaAggregate` (e.g. padded offsets 0,4,8) passes V1–V12 and projects `FieldAddr` at 0,4,5, reading the wrong bytes. The M8 extent claim (`§5.1:148`) is unverifiable for aggregates.
- Correction: Split V6 into scalar (`off == 0`, `width == byte_size`) and aggregate (`off == field.offset`, `width == field.byte_size`, canonical field alignment); make V10 a real verifier check that recomputes the typed layout from `fields` and compares offsets/size/alignment, or derive SSA offsets from the typed layout; add a positive mixed-padding fixture.
- Acceptance: `{I32, Bool, Bool}` is accepted and projects to offsets 0/4/5; a padded 0/4/8 aggregate is rejected; M8 `object_size` and `FieldAddr` offsets match.

**MAJOR — C2-EFFECT (§2.1 `effectsFor`, V1, §3 projection)**
- Evidence: `PROPOSAL.md:61` says `effectsFor` adds `Allocate` for `Alloca`. `src/ssa/typed.cpp:111-161` `expectedEffects` has no `StackAddr` arm, so it returns `None`; `:766-785` requires non-call effects to equal `expectedEffects` exactly.
- Wrong/missing: The blanket “`SsaEffect` maps to typed `Effect` bits” (`:110`) makes every `Alloca` project to `StackAddr` with `Allocate`, which the typed verifier rejects. `typed_ir.h`/`provenance.cpp` need no edit if `Alloca` is `None`, but the proposal does not say that.
- Correction: State that `Alloca` carries `None` (stack allocation is not an observable allocation effect), or add a `StackAddr → Allocate` exception; specify the exact per-kind effect table.
- Acceptance: an `Alloca` fixture passes typed `fromSsa` + `verify` at O0/O1/O2 and its dumped effect is the stated value.

**MAJOR — EFF-CALL (§2.1 `effectsFor`/`call_effects`, V1, §3)**
- Evidence: `effectsFor(const SsaInst&)` has no program/callee argument (`PROPOSAL.md:61`); V1 (`:92`) demands `effects == effectsFor(inst)`; `SsaProgram.call_effects` is defined but never used. `src/ssa/typed.cpp:766-777` requires `ReadMemory|WriteMemory|MayTrap|UnknownExternal` on every call and forbids unknown bits; `:2784-2786` adds all four.
- Wrong/missing: A one-argument factory cannot distinguish declared from undeclared calls or read `call_effects`; either V1 is unsatisfiable for declared calls or `call_effects` is dead. A declared read-only/`NoReturn` call mapped verbatim to typed effects fails typed verification; if the projection adds the four bits, the proposal’s “SsaEffect maps” is no longer literal.
- Correction: Make the factory `effectsFor(const SsaProgram&, const SsaInst&)` (or equivalent lookup); define calls as the conservative four bits plus declared extras; state that projection ORs the four conservative bits; add one declared-call test.
- Acceptance: a declared `readonly`/`noreturn` call fixture passes V1 and typed `verify`, and changing `call_effects` changes the dumped effect.

**MAJOR — ADDR-BIND (§2.1 `SsaSlot`/`SsaAggregate`, §2.3 V2/V4/V9)**
- Evidence: V4 (`PROPOSAL.md:95`) checks only the address class and its type against the access slot’s element; V2 (`:93`) only requires Alloca dest/slot range; V9 (`:100`) rejects address escapes but does not bind an address operand to the Alloca that produced it. `src/ssa/ssa.cpp:505-511` `require_defined` does not even visit `address` today.
- Wrong/missing: A load/store declared against slot A may carry an address produced by an Alloca for slot B when both elements have the same type; the alias table then treats two distinct allocas as one slot (`§5.1:141`, “different slots: NoAlias”). Two Allocas can also share a slot id because “slot ids unique” does not say per-program or per-function. A forged Address from a non-Alloca value passes V4/V9.
- Correction: Require every `Address` value to be a `SsaInst::Alloca` destination (exactly one), require `alloca.slot == access.slot`, one Alloca per slot, and globally unique slot/aggregate ids; add these to V2/V4/V9.
- Acceptance: a forged address and a two-Alloca/one-slot fixture are rejected; a valid scalar and aggregate fixture pass.

**MAJOR — DCE-SPEC (§2.3 V12, §3 DCE, §7.6)**
- Evidence: `PROPOSAL.md:61` gives `Alloca` the `Allocate` effect; `:103`/`:111` erase allocas with no remaining use. `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:311` makes DCE root “allocation/free effects”. `§7.6:203` lists only the ADCE deviation; there is no DCE deviation row.
- Wrong/missing: DCE deleting an `Allocate`-effecting Alloca is a silent deviation from the normative DCE contract, while the proposal presents the ADCE deviation as the only one.
- Correction: Either make `Alloca` effects `None` (and keep V12), or record a DCE deviation/equivalence argument in §7.6 with a spec reference and decision ID.
- Acceptance: the traceability row/argument exists, and a dead-Alloca fixture demonstrates the chosen behavior at O0/O1/O2.

**MAJOR — V12-PIPE (§2.3 V12, §5.2, §7.3)**
- Evidence: `include/langc/ssa/opt.h:41` has `bool verify_each_pass = true;`; `src/ssa/opt.cpp:2278-2282` verifies after every stage. `PROPOSAL.md:160-166` splits an aggregate slot into per-field scalar slots; `§7.3` runs `cfg-prune` (`:2216`) before `dce`. A field without accesses yields an unreferenced slot; a pruned last access leaves an unreferenced alloca.
- Wrong/missing: V12 fails mid-pipeline, before DCE can erase anything, so default verification rejects valid SROA/prune output. The proposal only says “allocas with no remaining use are erased” at final DCE.
- Correction: SROA must create only accessed fields (or immediately erase never-accessed field slots); every pass that removes an access must erase the owning alloca; or state that V12 is a final-pipeline invariant rather than a per-pass one.
- Acceptance: `verify_each_pass=true` on a fixture with an unused aggregate field and a pruned last access passes; the final program has no dead alloca.

**MAJOR — T1-SCOPE (§2.1 fixtures, §3 tests, §7.5)**
- Evidence: `PROPOSAL.md:50` and `:114` update only `tests/unit/ssa_opt_test.cpp:27-90`. But `tests/unit/ssa_test.cpp:41-165` builds `SsaProgram`/`SsaFunction` manually with `function.values` and calls `langc::ssa::verify` at `:41,62,87,112,138,165`; those fixtures set no `value_class` or `effects`, so V1/V9 would reject or change the reason for the six negative tests. `tests/unit/ssa_ir_test.cpp:733-787` also builds a manual `SsaProgram` for `fromSsa`.
- Wrong/missing: The claimed fixture update is incomplete; the six `ssa_test.cpp` negatives may still pass but no longer test their named rule, and the full-suite claim is not backed by a visible fixture change.
- Correction: Enumerate every manual builder (`ssa_opt_test.cpp`, `ssa_test.cpp`, `ssa_ir_test.cpp`); update them to the factory/effect API; make the six negatives assert the specific V-rule message rather than any failure.
- Acceptance: all 9 configurations × (20 + new) tests pass; each `ssa_test.cpp` negative rejects for its named rule, not V1; no silent waiver.

**MINOR — DUMP-CONTRACT (§3 optimizer, §5.2, §7.5)**
- Evidence: `PROPOSAL.md:111` claims “`--dump-passes` output for memory-free programs is unchanged”; `src/ssa/opt.cpp:2301-2303` prints an after-stage dump for every stage (`:2267-2272` header). `:25-155` `contract()` throws `"SSA optimization pass has no declared contract: "` for any stage missing from `contractTable`. `reports/m10/checks.tsv:46` pins `grep -c ";; after"` to 18 for O2.
- Wrong/missing: Adding six O2 stages and one O1 stage changes the dump and breaks the pinned count; new stages without contract rows throw immediately.
- Correction: add contract rows/version IDs for every new stage, update the dump check/count, and drop the “unchanged dump” claim (the claim can only hold for final LLVM IR).
- Acceptance: the updated `opt-dump-contract` check passes and no stage throws.

**MINOR — FIELD-DOMAIN (§2.1 `SsaField`/`SsaSlot`, V10)**
- Evidence: `PROPOSAL.md:33` comments `SsaField.type` as “I32 (4) or Bool (1) only”, but no V rule enforces it; V10 (`:101`) computes `field.offset % width(field.type)`. `include/langc/sema/hir.h:12` still admits `Unit`, `Never`, `Error`; typed layout of `Unit`/`Never` is size 0.
- Wrong/missing: A `Unit`/`Never` field yields division by zero in V10 and a zero-byte alloca; a comment is not a verifier rule.
- Correction: add a V rule restricting `SsaField.type` and scalar `SsaSlot.element` to `{I32, Bool}`; reject other `TypeKind`s.
- Acceptance: `Unit`/`Never`/`Error` field fixtures are rejected by the named rule.

**MINOR — OWNER-PROP (§9.3b, §9.4, §7.6, §8)**
- Evidence: `PROPOSAL.md:233` says option (b) reduces “§7.3 and §5.2” to SROA + slot-promote + alias; `:235` still requires “exactly 1 analysis + 6 transformations”; `:203` still lists the memory transforms as closed; `:13` and `:213` cite “§9.3b” for the ADCE deviation, but ADCE is §9.5/§9.6.
- Wrong/missing: Under option (b) the acceptance and traceability text contradict the reduced deliverable, and the cross-reference points at the gate-deferral decision rather than ADCE.
- Correction: make §9.4/§7.6/§7.7 conditional on (a)/(b), and fix the cross-references to §9.5/§9.6.
- Acceptance: either owner choice produces one consistent deliverable count, pipeline, and traceability list.

**MINOR — GATE-WORD (§7.5)**
- Evidence: `PROPOSAL.md:199` says “Gate 0 FAIL, 9 configurations × (20 + new) tests”.
- Wrong/missing: “Gate 0 FAIL” reads as “Gate zero failed”; a reviewer cannot certify whether this means zero failing checks or a gate named “0” that must fail.
- Correction: write “0 failing checks” (or “Gate: 0 FAIL” if that is the intended gate name).
- Acceptance: the acceptance line is unambiguous to a later reviewer.

Round-2 status: resolved — C3 (GVN skips Alloca, `:111`), C4 (`:78` refusal + mutation pin), N3 (pipeline order/self-validating promotion), M4 (§8/§9.5/§9.6), N6 (six independent decisions; O1 promotion framed as conformance), B1 (§3 byte-size alloca/align/typed zero store), m2 (§6 per-fixture delta), m3 (printer arms + load-cse call barrier, except DUMP-CONTRACT), m5 (§5.2 zero-init/scalar-only), scalar N7 (V7 `byte_size == width(element)`), and the internal V12/DCE-root contradiction (DCE now roots stores and erases dead allocas). Not fully resolved — C2 (C2-EFFECT/AGG-RULES/AGG-LAYOUT), M7-AGG (AGG-RULES/AGG-LAYOUT), M7-EFF (EFF-CALL), V6 (AGG-LAYOUT), aggregate N7 (AGG-LAYOUT), T1 (T1-SCOPE), m1 (DCE-SPEC/V12-PIPE), m4 (AGG-RULES/ADDR-BIND). The proposal is directionally correct and the scalar mapping is now expressible, but the aggregate rules, effect construction, address binding, and mid-pipeline V12 still admit wrong or unverifiable IR. No files were modified; `578c1ae` is unchanged.

Skipped: I did not build/run the proposal’s future tests (they do not exist yet); review is text + repository evidence only. Risk: the aggregate findings assume `FieldAddr`/`load` offsets must follow the natural typed layout, which is exactly what `src/ssa/provenance.cpp:831-900` produces today.
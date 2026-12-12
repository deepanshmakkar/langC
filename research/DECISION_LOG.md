# Decision log

Append-only record of significant architectural, semantic, IR and optimization
decisions, blockers and rejected approaches. Routine implementation details and
duplicated report contents belong in `reports/`, not here. Each entry: decision,
rationale, alternatives, strongest counterargument, evidence link, commit.

## D01 — Typed SSA delivered at the IR/model boundary (M8)
- Decision: M8 delivers the complete typed-SSA engine and verifier at the IR/model
  boundary; frontend keeps the accepted scalar subset and the driver lowers to the
  project SSA, constructs a typed projection and verifies it.
- Rationale: owner-approved scope amendment; keeps one verified path for accepted
  source constructs without new syntax.
- Alternatives: full source-level opcode coverage (out of MVP scope); parallel
  disconnected typed IR (rejected — unverified in practice).
- Counterargument: synthetic fixtures can pass while source-to-typed lowering stays
  untested; mitigated by driver wiring and TRACEABILITY.md.
- Evidence: `SCOPE.md` §12 (2026-11-18), `reports/m8/TRACEABILITY.md`, commit
  `efcb244`.

## D02 — Hybrid extent/provenance model for slab-addressable references (M8)
- Decision: enforce extents for compiler-owned objects with known size metadata
  (stack objects, fixed globals, string literals); dynamic slice/string references are
  inseparable pointer-length pairs; dynamic extents belong to their allocation
  operation (no runtime registry); `element.addr` proofs must match the exact pair and
  preserve provenance; dynamic extent validity is a trusted-lowering/caller obligation,
  and unknown/foreign provenance is never promoted to a verified extent.
- Rationale: owner decision (option 3); fits the existing typed IR (no allocation-size
  table, no array kind), avoids inventing runtime metadata for an MVP.
- Alternatives: (1) full extent metadata for every object — larger IR and lowering
  change; (2) declare all slice/string extents trusted — no verification at all.
- Counterargument: "unknown provenance is unchecked" can hide real bugs; mitigated by
  conservative rejection of ambiguity and by pinning every known-origin category with
  negative fixtures.
- Evidence: `reports/m8/OWNER_DECISION_EXTENTS.md`,
  `reports/m8/BLOCKER_DESIGN.md` §8, `tests/unit/ssa_ir_test.cpp`
  (`testVerifierPinMatrix`), commit `efcb244`.

## D03 — Provenance cells carry enum type and origin; ambiguity is conservative (M8)
- Decision: provenance cells track enum type, variant, origin and `type_conflict`;
  joins keep a type only when both sides agree or one is unwritten; guard refinement is
  rejected when the cell's type conflicts or an edge origin is ambiguous.
- Rationale: two independent findings (round 6, round 8) showed type laundering and
  order-dependent merges; conservative joins are cheap and sound.
- Alternatives: least-upper-bound enum typing (needs a subtyping lattice the IR does
  not have); rejecting all joins (too imprecise, kills existing fixtures).
- Counterargument: planted guards that should refine get rejected, losing precision;
  accepted because failures are compile-time diagnostics, not miscompiles.
- Evidence: `reports/m8/FIXES_CODE_ROUND_8.md`, `FIXES_CODE_ROUND_23.md`,
  `reports/m8/REVIEW_CODE_ROUND_23.md` (PASS), commit `efcb244`.

## D04 — M9 optimizes the emitted project SSA, not the typed verification IR (2026-11-22)

`--opt=O1` runs on `langc::ssa::SsaProgram` immediately after `langc::ssa::verify` and
before the typed projection (`src/driver/main.cpp`).

- **Rationale:** the typed IR floor (M8) has no lowering path; the backend consumes the
  project SSA. Optimizing there keeps the pipeline single-source and M9's contract is a
  deterministic pass framework with analysis invalidation, not a second IR dialect.
- **Alternatives:** (a) lower typed IR to LLVM and optimize there — reopens M8's IR
  boundary and duplicates the LLVM pipeline; (b) optimize the typed IR and lower it —
  requires typed-IR lowering that M8 deliberately left out of scope. Both expand M9
  beyond the authorized boundary.
- **Strongest counterargument:** project SSA is scalar and control-flow-only, so the pass
  set cannot show memory/aggregate optimizations; a reader may judge M9 thin.
  Response: the framework (contracts, invalidation, verification per pass, dumps,
  timing) is the deliverable; richer passes are M10.
- **Evidence:** reports/m9/opt_vs_baseline.tsv (IR bytes −19% to −60% on fold/branch
  workloads), reports/m9/checks.tsv, tests/unit/ssa_opt_test.cpp.

## D05 — M9 optimizer accepted with documented precision limits (2026-11-22)
- Decision: accept M9 (pass framework, SCCP, constant folding, instruction combining, CFG prune/merge, DCE, GVN/CSE) at the emitted project-SSA boundary.
- Rationale: independent review round 8 returned PASS with no findings after eight rounds; O0 output stays byte-identical to M8 and every trap probe is preserved at O1.
- Alternatives rejected: edge-tracked SCCP now (sound but larger change; precision-only gain, no current workload exposes it); optimizing the typed verification model (no lowering; D04).
- Strongest counterargument: without edge tracking SCCP leaves branches that an executable-edge lattice would fold, so the pass is weaker than spec §9.1 sketches; recorded as a limit, testable by `testSccpKeepsEdgelessComparisonBranch`.
- Evidence: reports/m9/REVIEW_CODE_ROUND_8.md, reports/m9/checks.tsv (92 PASS), reports/m9/test_counts.tsv (9x20), reports/m9/opt_vs_baseline.tsv; commit follows this entry.

## D06 — M10a: optimizer extensions at the project-SSA boundary; M10b deferred (2026-11-22)

- Context: owner decision (2026-11-22) approved M10a and deferred M10b (stack-slot promotion, SROA, alias analysis, memory optimizations) pending a separate IR-substrate expansion.
- Decision: extend the emitted project SSA optimizer with post-dominators, natural-loop analysis, preheader canonicalization, conservative pure/non-trapping LICM, bounded induction-variable simplification, strength reduction, ADCE, call-graph-based budgeted inlining and executable-edge-tracked SCCP; add an O2 pipeline while O1 keeps the accepted M9 stage list unchanged.
- Rationale: the projected typed IR is verification-only (D01/D04) and has no lowering, so all optimization must target the IR the backend consumes; the M9 SCCP limitation (value-only lattice, no executable-edge tracking) was explicitly assigned to M10a and is now fixed with a monotone edge lattice.
- Inlining budget: general inlining requires at least two call sites (duplication must amortize); a single-call, single-block, phi-free wrapper is spliced in place at a tail call, which avoids a continuation block and result phi.
- Alternatives rejected: inline regardless of call-site count (measured IR growth on `double_neg`/`dup_expr` with no backend or runtime benefit at this stage); expanding the IR for memory passes inside M10a (deferred to M10b by owner decision).
- Strongest counterargument: with no register allocator or LLVM-side inlining disabled, inlining cannot show a runtime win here; the honest evidence is IR-shape and trap/status equivalence, not speed. Recorded as a limit in `reports/m10/M10_IMPLEMENTATION.md`.
- Evidence: reports/m10/M10_IMPLEMENTATION.md, reports/m10/TRACEABILITY.md, reports/m10/checks.tsv, reports/m10/test_counts.tsv, reports/m10/opt_vs_baseline.tsv, reports/m10/baseline_476198c.tsv, reports/m10/mutations.sh.

## D07 — M10a accepted (2026-11-23)

- Decision: accept M10a as delivered — the O2 pipeline over the emitted project SSA (SCCP with executable-edge tracking, loop canonicalization, pure non-trapping LICM, IV simplification, strength reduction, ADCE, budgeted inlining) with the gate and independent review recorded.
- Scope boundary: M10b (stack-slot promotion, SROA, alias analysis, memory optimizations) stays deferred; it needs a separately authorized IR-substrate expansion (no slots, loads/stores, aggregates, array extents or alias metadata exist in the optimized IR — `reports/m10/TRACEABILITY.md`).
- Evidence: `reports/m10/REVIEW_CODE_ROUND_9.md` (PASS, no findings), 95-check gate, 20 mutants, 16-workload O0/O1/O2 differential, IR/executable measurements against the 476198c baseline.
- Residual limits, recorded rather than waived: no runtime or binary-size benefit is claimed at `clang++ -O0`; inlining grows project IR on two workloads; loop and inlining evidence is IR-level (the source corpus has no loop syntax); SCCP keeps both arms marked when a condition becomes constant only after the first scan.
- Rejected alternatives: (a) claiming a performance win from IR-size reductions alone — the backend is `-O0` and the corpus is start-up dominated; (b) folding the deferred memory passes into M10a — they require IR capabilities that M10a was explicitly barred from adding.

## D08 — M10b: slot/aggregate memory substrate and memory optimizations (2026-11-23)

- Context: M10a (D07) deliberately left the memory half of M10 undone because the optimized project SSA is scalar-only. The owner approved (m03767) the IR amendment proposed in `reports/m10b/PROPOSAL.md` revision 10: slots, aggregates, alloca/load/store, value classes, effect declarations, and six transformations with conservative alias analysis; M10b is part of the compiler's research record.
- Decision: extend the emitted project SSA with `SsaSlot`/`SsaAggregate`/`SsaField`, `Alloca`/`Load`/`Store`, `SsaValueClass`, and `SsaEffect` declarations (`include/langc/ssa/ssa.h`); enforce V1–V11 in `src/ssa/ssa.cpp`; project memory IR into the M8 typed model (pointer-typed `StackAddr`, `FieldAddr`, `Load`, `Store`) so provenance/extent checks still apply; implement SROA, slot promotion (O1), store forwarding, load CSE, dead-store elimination and load LICM (O2) over a slot-identity alias model, with GVN skipping memory operations and inlining refusing slot-bearing callees.
- Rationale: (a) the backend consumes this IR, so this is the only place optimization can pay off; (b) slot identity plus the no-escape invariant (V9) makes a *conservative but sound* alias answer cheap; (c) keeping the typed projection means every new form is re-verified by the M8 provenance/extent model instead of bypassing it; (d) per-level byte equality proves the amendment is inert for the existing scalar corpus.
- Alternatives rejected: (a) optimizing the typed verification IR — it has no lowering (D04); (b) an alias analysis with points-to sets or allocation-site tracking — no address escape exists in verified IR, so it would add cost without precision; (c) promoting multi-store slots with phi insertion — deferred, needs dominance-frontier construction; (d) cross-block memory optimization — needs memory SSA, recorded as a gap in `reports/m10b/TRACEABILITY.md`; (e) emitting LLVM memory ops without the typed projection — would let malformed memory IR through the verifier.
- Strongest counterargument: no source program can allocate a slot yet, so the passes cannot show a runtime or code-size win; the honest evidence is IR-level fixtures, mutation results and byte equality. Recorded as a limitation rather than papered over.
- Known failure modes found during implementation and kept as evidence: store-only slot promotion erased the last access and with it the alloca and its write (a write with no remaining observer; removal belongs to DCE, not promotion — fixed by requiring at least one load, pinned by `testStoreIsDceRoot`); `naturalLoops` walked past the header; `loadLicm` iterated `std::vector<bool>` members as block ids; an inlining fixture had a promotable callee, so it proved nothing.
- Evidence: `reports/m10b/M10B_IMPLEMENTATION.md`, `reports/m10b/RESEARCH_RECORD.md`, `reports/m10b/TRACEABILITY.md`, `reports/m10b/byte_equality.tsv` (48/48), `reports/m10b/opt_vs_baseline_578c1ae.tsv`, `reports/m10b/baseline_578c1ae.tsv`, `reports/m10b/mutations.sh` + `mutations.log` (one `killed` line per mutant, each naming its failing assertion; the count is `grep -c killed reports/m10b/mutations.log`), `reports/m10b/checks.tsv`.

## D09 — Evidence labelling: correctness, IR shape, cost and runtime stay separate (2026-11-23)

- Decision: every M10b claim is labelled as one of correctness evidence (tests, mutants, differential, byte equality), IR-shape evidence (IR bytes, stage dumps, pass deltas), compilation cost (gate rebuilds, pass timings), or runtime performance (executable measurements). Runtime performance is *not* claimed for M10b: the backend is `clang++ -O0`, the 16-workload corpus is start-up dominated, and no workload contains slots.
- Rationale: IR-size reductions are not speedups; claiming them as such would be the easiest false statement in this milestone. O0 byte equality is the control that keeps the claim honest.
- Alternative rejected: publishing the IR-byte table as a performance result — it would misrepresent both the backend and the corpus.
- Evidence: `reports/m10b/M10B_IMPLEMENTATION.md` §6–7, `reports/m10b/RESEARCH_RECORD.md` §Measurements/§What would falsify.

## D10 — The verifier owns the effect table; a slot without an alloca is rejected (2026-11-27)

- Decision: `verify` now rejects a declared slot that no `Alloca` allocates and validates `program.call_effects` as a program-wide table (index in range, at most one entry per function), before any instruction is checked. A function that is never called may have no entry; a call whose callee has none is rejected in `effectsFor`. The duplicate arm inside `effectsFor` was deleted because the table scan runs first and makes it unreachable; the mutant `call-duplicate-not-thrown` was removed with it (46 mutants remain, 46 killed).
- Rationale: V2 promises exactly one alloca per slot and the proposal promises a validated effect table; a verifier gap that no fixture reaches is still a gap, and keeping a second unreachable duplicate check would be the same dead-guard defect rounds 8–10 already fixed twice.
- Consequence: `reports/m10b/mutations.log` has no `no diagnostic captured` lines — the reason grep now also accepts the randomized test's `memory iteration`, the `missing diagnostic` line and any `SSA ` diagnostic.
- Evidence: `reports/m10b/FIXES_CODE_ROUND_11.md`, `tests/unit/ssa_opt_test.cpp` (`testVerifierMemoryRules`, the call-effect test), `reports/m10b/mutations.log`.

## D11 — alternative reviewer route: M11 and M12 (2026-11-28, extended 2026-11-29)

- Decision: after three provider-funded `reviewer` attempts failed with HTTP 402 before tool use, the owner approved `opencode-go/beam-free` Reflection Beam 1.0 501B A23B at accepted `xhigh` reasoning as an M11-only fresh, read-only, independent reviewer route. Acceptance criteria were unchanged.
- Rationale: preserve the required independent review gate without treating a failed delegate as a verdict.
- Outcome: M11 round 5 PASS, 0 findings, after round 4 defects were fixed; recorded in `reports/m11/review-round-5.md` and `PROJECT_LEDGER.md`. M12 PASS with 0 findings in fresh round `del_mx1w9b0i_zbb2`, recorded in `reports/m12/reviewer-final.txt` and `PROJECT_LEDGER.md`.
- M12 extension (owner `m07945`): the same alternative route is explicitly authorized for M12 only. Provider OpenCode Go, model `opencode-go/beam-free`, strongest supported reasoning (`xhigh`), fresh context, read-only and independent of the implementer. The reviewer must verify amended scope/acceptance criteria, implementation/integration/regressions, automated evidence correspondence, unresolved defects, and issue an explicit PASS or NEEDS_CHANGES. Acceptance and independence requirements are unchanged; `m07911` source-level deferrals remain in force. This does not authorize Beam Free for subsequent milestones.
- Evidence: owner messages `m04022` and `m07945`; `reports/m12/OWNER_BLOCKER.md`; `PROJECT_LEDGER.md` D11/B03.

## D12 — M12 source-level expansion explicitly deferred (2026-11-29)

- Decision: owner `m07085`, reaffirmed by owner `m07911`, explicitly deferred floating-point source support, non-i32 integer-width source support, `extern "C"`, `unsafe`, bundled modules and their canonical language-side fixtures from M12. M12 remains inside the frozen source subset in `SCOPE.md` §3.
- Rationale: `SCOPE.md` §3 freezes those constructs out; §12 had no M12 amendment. §9.2's full-milestone table cannot by itself expand the approved subset.
- Consequence: deferred features must not be implemented or used as M12 acceptance criteria without a separate owner decision. No milestone number is assigned. Existing M12 backend/runtime implementation and evidence are preserved; all remaining in-scope acceptance and independent review requirements stand.
- Evidence: `SCOPE.md` §12, `PROJECT_LEDGER.md` D12 and event log, owner messages `m07085` and `m07911`.

## D13 — M13 source-level expansion and reviewer route (2026-11-29)

- Decision: owner `m08061` authorized M13 to take up the capabilities deferred by `m07085`/`m07911`: floating-point source support, additional integer widths/non-i32 scalars, source-level `extern "C"`, source-level `unsafe`, bundled modules and canonical language-side source/library fixtures. This is M13-specific; `m07911` remains historically accurate and M12 is not reopened.
- Scope boundary: the exact source subset is recorded in `SCOPE.md` §3 “M13 owner-approved source-level extension” and §12. M13 retains the normative scheduling/liveness/linear-scan/spill/frame-lowering gate. No M14+ feature, normative spec edit or unrelated relaxation is authorized.
- Reviewer route: owner `m08061` extended D11 to M13 only. Authorized model `opencode-go/beam-free` (Reflection Beam), strongest supported reasoning configuration, fresh context, read-only repository access, independent of the implementer. DeepSeek V4.1 Flash is not required for M13 review and its prior HTTP 402 failure must not block progress. Acceptance criteria are unchanged.
- Rationale: source-level fixtures must exercise the actual parser→sema→IR→backend→runtime path; synthetic IR alone cannot satisfy the owner-authorized expansion. The bounded subset keeps the work coherent with the present compiler architecture without silently pulling in later-milestone features.
- Evidence: owner message `m08061`; `SCOPE.md` §3/§12; `PROJECT_LEDGER.md` D13; `reports/m13/IMPLEMENTATION_PLAN.md`.

## D14 — M14 authorization and D11 reviewer extension (2026-11-30)

- Decision: owner `m12851` explicitly authorizes M14 implementation after recording this decision and completing dependency analysis/planning. M14 uses its existing §9.2 definition and normative gate; no arbitrary scope expansion, no carrying deferred work into M14 without an explicit basis, and no M15+ or M12/M13 reopening.
- Source boundary: the M13 source subset in `SCOPE.md` §3 remains frozen. M14 may build on capabilities accepted in earlier milestones but may not silently expand the source language or reinterpret M13 deferrals. Any new source-language or semantic capability requires a separate owner decision.
- M13 status: owner `m12851` states M13 review remains pending and names DeepSeek V4.1 Flash `max` as the previously authorized M13 reviewer. Repository records instead show M13 independent PASS under D13's Beam route (`reports/m13/reviewer-round2.txt`, `reports/m13/reviewer-round3.txt`) and accepted commits `f58bd8c`, `6882a6d`, `9c6ca12`. This discrepancy is recorded; no M13 criterion, verdict or acceptance record is reopened or changed. The owner condition that M13 pass before M14 implementation is already satisfied by existing evidence.
- Reviewer route: owner `m12851` extends D11 to M14 only. Authorized provider OpenCode Go, model `opencode-go/beam-free` (Reflection Beam), strongest available supported reasoning, fresh context, read-only repository access, independent of the HungerG Free implementer session. The actual reasoning configuration used must be recorded at review dispatch; do not assume Beam supports DeepSeek's `max` variant. Acceptance criteria and verification standards are unchanged.
- Rationale: M14 requires an independent graph-coloring allocator and backend-hardening gate while preserving the accepted linear-scan path and frozen source scope. A milestone-specific D11 extension avoids reusing an unauthorized reviewer route.
- Records required by owner: `SCOPE.md` §12, this D14 entry, `PROJECT_LEDGER.md`, `reports/m14/OWNER_BLOCKER.md`. Historical D11/D12/D13 entries are preserved.
- Evidence: owner message `m12851`; `reports/m14/OWNER_BLOCKER.md`; `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:100-104`.

## D15 — M15 authorization (2026-11-30)

- Decision: owner `m13545` explicitly authorizes M15 implementation. M15 uses the existing §9.2 definition and normative gate at `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:106-110`, with `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md`, `03_IR_AND_OPTIMIZATION_SPEC.md:270`, `04_X86_64_BACKEND_SPEC.md:284-287` and §8 lines 190-212 as relevant contracts.
- Boundary: M1–M14 are accepted and remain frozen; no earlier source/semantic scope is reopened. M16 and arbitrary scope expansion are not authorized.
- Records: `SCOPE.md` §12, this D15 entry and `PROJECT_LEDGER.md` D15/current state.
- Evidence: owner message `m13545`.

## D16 — M15 bounded scope and environment substitutes (2026-11-30)

- Decision: owner `m14065` amends M15 only. Original GDB stepping/stack-trace and usable runtime `perf` output remain normative but are ENVIRONMENT_BLOCKED (no GDB/perf, `perf_event_paranoid=2`, no sudo). They are NOT claimed passed.
- Authorized substitutes: static line-table/CFI verification, source/function/code correspondence and consistency checks; documented profiling commands, prerequisites and reproducible instructions for suitable environments.
- CLI boundary: only tooling/CLI explicitly named in authoritative M15 definition. Full spec 06 §2–§3 is not authorized by reference; conflicts must be documented and escalated separately.
- Records: `SCOPE.md` §12, `PROJECT_LEDGER.md`, `reports/m15/OWNER_BLOCKER.md`, milestone acceptance records. Normative spec unchanged.
- Evidence: owner message `m14065`.

## D17 — Post-M16 language expansion programme (2026-12-01)

Owner authorization: implement previously deferred language capabilities (structs, enums, arrays, slices, strings, traits, generics, closures, source-level loops, full ownership/borrowing checker), plus extensive fuzzing, benchmarking, additional optimizations and complete documentation. M1–M16 remain closed and are not reopened; historical deferrals preserved. Normative spec files remain read-only. Delivered as new milestones M17+ in dependency order; see `reports/post-m16/ROADMAP.md`. Implementer: opencode-go/hungerg-free; reviewer: deepseek/deepseek-flash (max).

## D18 — M17 closure scope: source-level loops, mutable bindings, logical operators (2026-12-02)

- Context: M17 was the live roadmap milestone but shipped without accepted evidence. HEAD additionally contained unauthorised source-level work: C-style `for` loops (`d83f844`), `let mut` bindings and assignment (`505a592`), and `&&`/`||` (`80a3a65`). The M2 gates `langc_check_contract` and `langc_m2_golden` failed because `tests/golden/negative/logical.lang` still asserted `E0701` for `&&`.
- Decision: owner `m00224` chose option B from `reports/m17/OWNER_BLOCKER.md`. M17 closes with `while`, `break`, `continue`, `let mut` bindings and assignment expressions, C-style `for` loops, and short-circuit `&&`/`||`. These capabilities are the M17 subset and are recorded in `SCOPE.md` §12. No roadmap renumbering: M18 remains structs and enums per `reports/post-m16/ROADMAP.md`.
- Explicitly not authorised: `!` on `bool`, `loop` expressions, `match`, structs, enums, arrays, slices, strings, traits, generics, closures, ownership/borrowing expansion beyond the loop-aware initialization fixes below.
- Semantics fixed by this concentration: `continue` inside `for` runs the step clause (`for` is a first-class AST/HIR node with a MIR latch block, not a `while` desugar); `break`/`continue` outside a loop is `E0503`; block-like statements do not require a trailing `;`.
- Ownership fixes required to make loops usable: loop-local `let` initialisation is no longer reported as `E0409`; the initialization fixpoint terminates on blocks that both kill and re-initialise a local; MIR locals carry binding names so diagnostics name the binding instead of `#N`.
- Records: `SCOPE.md` §12, this D18 entry, `PROJECT_LEDGER.md`, `reports/m17/`.
- Evidence: owner message `m00224`; `reports/m17/OWNER_BLOCKER.md`.

## D19 — M18 scope: structs and enums, sema-flattened aggregates (2026-12-06)

- Context: M17 closed (`reports/m17/review-round2.txt`, commit `affe1fe`). M18 is the next D17 roadmap milestone: "structs and enums (aggregates, construction, field access, pattern matching minimal)".
- Decision: owner `m00885` ("continue on the next milestone"). M18 delivers same-module nominal structs and enums, struct literals, `Enum::Variant`/`Enum::Variant(payload)` construction, scalar field read/write (including nested paths), and `match` over enums, `bool` and integer scrutinees with `_`, literal and variant patterns. Full statement of the accepted subset in `SCOPE.md` §15.
- Implementation boundary chosen to keep the milestone reviewable: sema flattens each aggregate value into one scalar local per leaf (`__tag`/`__payload.<V>` for enums, dotted paths for nested structs), so no new HIR/MIR/SSA value kind, aggregate ABI, or backend lowering is introduced.
- Deferred to later milestones (all `E0701`): aggregate parameters and results (ABI/sret work), enum payloads of aggregate type, aggregate pointers/references, generic/recursive aggregates, cross-module aggregates, `impl`/`Drop`, `match` on structs, `if let`/`while let`, OR/guard/nested patterns.
- Consequential test changes: `tests/golden/negative/struct_decl.lang` no longer holds (structs are legal); it is replaced by `trait_decl.lang E0701`, and `tests/m2/frontend_contract_test.sh` checks a `trait` declaration instead of a `struct` declaration. New M18 negatives cover `E0201`, `E0202`, `E0301`, `E0409`, `E0501`, `E0502` and `E0701`.
- Records: `SCOPE.md` §15, this D19 entry, `PROJECT_LEDGER.md`, `reports/m18/`.
- Evidence: owner message `m00885`; `reports/m18/FINAL_REPORT.md`.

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

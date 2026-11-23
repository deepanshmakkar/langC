# M10 authorization proposal — advanced optimizer

Prepared 2026-11-22 against M9 `476198c` (accepted, review round 8 PASS). No code, tests or
specifications were changed.

## 1. Normative M10 requirement

`08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80` and `SCOPE.md:414`: stack-slot promotion,
SROA, conservative alias analysis, ADCE, loop canonicalization, LICM, induction-variable
simplification, budgeted inlining and only justified memory transformations.
Gate: each pass has isolated tests, a correctness argument, a before/after benchmark and
explicit limitations; "no pass ships solely for checklist completeness".

`03_IR_AND_OPTIMIZATION_SPEC.md:272-321` fixes the per-pass contracts (ADCE
control-dependence marking, LICM no speculation of trapping ops, IV/strength reduction
preserving checked overflow and termination, inlining budgets/evaluation order, stack-slot
promotion and SROA preconditions, alias rules at §5) and the O2 pipeline definition.

## 2. Blocking fact: the current IR has no memory substrate

The optimized representation (`include/langc/ssa/ssa.h`) is scalar-only: `SsaInst::Kind`
covers constants, unary/binary, call and cast; there are no loads/stores, stack slots,
aggregate types, allocation or escape information, and no provenance. M9 stated this
boundary explicitly (`reports/m9/M9_IMPLEMENTATION.md:120`: "control-flow only. Richer
passes are M10").

Consequence: **stack-slot promotion, SROA, alias analysis, redundant load/store
elimination and the "justified memory transformations" clause cannot be implemented on the
current IR** without first adding memory/aggregate instructions, slot and escape metadata,
and alias-relevant provenance. That is an IR-surface (semantic) change, not an optimization
pass, and is therefore an owner decision under AGENTS.md.

## 3. Proposed M10 scope (recommended)

**M10a — executable on the current IR, no substrate change**
1. Pass-manager extensions: post-dominators/control dependence, loop analysis (natural
   loops, preheaders), call graph with recursion and size accounting, code-growth budget and
   O2 level/CLI plumbing (`--opt=O2`); analysis invalidation kept explicit.
2. ADCE (control-dependence marking from post-dominators; never removes observable traps,
   calls or termination changes).
3. Loop canonicalization (preheader insertion, dedicated exits, single backedge) and
   simplification; must preserve trap paths and phi semantics.
4. LICM for pure, non-trapping operations only; no memory hoisting (no substrate).
5. Induction-variable simplification/strength reduction limited to canonical loops with a
   range proof, preserving checked arithmetic behaviour and termination; document that the
   runtime trap helpers remain observable calls.
6. Budgeted inlining (monomorphic, deterministic code-growth budget, recursion detection,
   argument evaluation order, trap order, source locations).
7. SCCP executable-edge tracking (see §4).
8. Evidence: per-pass unit and negative fixtures, verifier after each pass, randomized
   differential (extend the existing 200-program generator to loops), O1-vs-O2 and
   O0-vs-O2 execution differential, benchmark before/after against the M9 baseline
   (`reports/m9/opt_vs_baseline.tsv`), explicit limitations per pass.

**M10b — blocked, requires an owner-authorized IR expansion**
Stack-slot promotion, SROA, conservative alias analysis, memory GVN/CSE and memory
transformations. Options for the owner:
- (a) authorize an M10 IR-substrate amendment (memory instructions, named slots, aggregate
  layout, escape/alias metadata, provenance) and include M10b in this milestone; or
- (b) keep M10a only, record M10b as deferred with traceability in
  `reports/m10/TRACEABILITY.md`, and sequence it with the typed-SSA/backend work (M11) where
  memory is reintroduced; or
- (c) a different boundary.

Recommendation: (b) for this milestone, because the substrate is a multi-week semantic
change with its own verifier and gate, while M10a delivers the loop/ADCE/inlining/O2
value now; SCCP edge tracking then also lands where branch facts matter. If the owner wants
the full M10 checklist closed, (a) must come with an explicit scope amendment and an M10b
gate — not silently folded in.

## 4. SCCP executable-edge limitation

Current state: value-only lattice (`src/ssa/opt.cpp`, documented at
`reports/m9/M9_IMPLEMENTATION.md:93-112`, pinned by `testSccpKeepsEdgelessComparisonBranch`).
`03_IR_AND_OPTIMIZATION_SPEC.md:317-319` names executable-edge tracking in the mandatory
algorithm contract, so this is a known spec-precision gap, sound but weaker.

Recommendation: **address inside M10** (M10a item 7), not retain as debt. Rationale: the
delta is small and local (editable-edge lattice + executable-block propagation); it removes
a spec deviation while the pass is still fresh; loop canonicalization and ADCE both benefit
from sharper branch facts. Cost: one pass rewrite plus flipping the precision-limit fixture
and re-blessing the measured IR sizes; risk of over-folding trap edges is controlled by the
existing trap/differential suite. If deferred, it must stay in the ledger and be revisited
before any pass relies on branch facts — which M10a would.

## 5. Prerequisites

- M9 accepted (`476198c`), gate 92 PASS, 9×20 tests, O0 output byte-identical to M8.
- Deterministic pass manager with named/versioned contracts, per-pass verification and
  measurements (exists; M10 extends contracts and adds O2).
- Verifier strictness already established in M8/M9 (dominance, phi edges, predecessor
  cache, result types, trap semantics).
- Synthetic loop and call-graph fixtures: the source corpus has no loops, so M10 evidence
  must come from hand-built IR fixtures plus new workload programs (`reports/m10/workloads/`)
  or a minimal loop-capable source construct. **Note:** adding source syntax is out of scope;
  IR-level fixtures are the compliant route, which limits end-to-end benchmark claims —
  inlining/loop benchmarks would be IR-level, not source-level. This limitation must be
  stated in the M10 report.

## 6. Dependencies, risks

- Dependencies: M9 optimizer API/contracts; verifier; driver CLI; measurement harness
  (`reports/m9/measure_opt.sh`); existing random program generator.
- Risk 1: IR-level-only evidence for loops/inlining (no source loops) — benchmark credibility
  limited; mitigate with IR-level instruction-count evidence and explicit limitation notes.
- Risk 2: inlining across functions in a single-file program also changes the emitted LLVM IR
  shape; must keep O0 byte-identical and preserve trap/drop order.
- Risk 3: ADCE/LICM/IV can silently change trap timing or loop termination; requires
  differential execution plus targeted adversarial fixtures.
- Risk 4: executable-edge SCCP changes measured IR sizes and the precision fixture; re-bless
  baselines and keep before/after records (no silent number changes).
- Risk 5: scope creep toward the blocked memory passes; the proposal isolates them behind an
  owner decision.

## 7. Acceptance criteria for M10a (proposed)

1. Each of ADCE, loop canonicalization, LICM, IV simplification/strength reduction,
   budgeted inlining and edge-tracked SCCP has: isolated positive/negative fixtures,
   verifier-after-pass, a written correctness argument, a before/after measurement and an
   explicit limitations note in `reports/m10/`.
2. O2 pipeline defined, versioned and deterministic (repeated runs byte-identical, dumps
   stable); `--opt=O2` documented; O0 IR still byte-identical to `476198c`.
3. Optimized/unoptimized differential agreement on all corpus/workload programs, including
   trap programs and a new loop/trap adversarial set.
4. Randomized invariant testing extended to loops (seeded, reproducible), with the pass
   pipeline enabled.
5. Full gate (`reports/m10/run_checks.sh`) 0 FAIL, all presets, format/tidy, plus frozen
   diff + hash and an independent reviewer PASS before commit.
6. `research/DECISION_LOG.md` entry for O2 scope and SCCP edge tracking; ledger records M10b
   as deferred or authorized.

## 8. Owner decisions requested

1. Approve M10a as the M10 scope and the M10b deferral (option b), or authorize the
   IR-substrate amendment (option a) with its own gate.
2. Confirm SCCP executable-edge tracking lands in M10a (recommended) rather than remaining
   technical debt.
3. Confirm that IR-level fixtures (no new source syntax) are acceptable evidence for loop and
   inlining passes in M10.

No work starts until the owner answers; M9 remains the accepted head.

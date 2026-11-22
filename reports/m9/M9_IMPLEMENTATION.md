# M9 — Optimizer framework and core passes

Status: implemented, gate green, awaiting independent review (not committed).

## Boundary

`--opt=O1` optimizes the emitted project SSA (`langc::ssa::SsaProgram`) right after
`langc::ssa::verify` in `src/driver/main.cpp`, before the typed projection. The typed IR
remains the M8 verification model; it has no lowering path. Decision and alternatives:
`research/DECISION_LOG.md` D04.

Default is `--opt=O0`: the pipeline is skipped and output is byte-identical to M8.

## Pass framework

`include/langc/ssa/opt.h`:

- `PassContract {name, version, preconditions, postconditions, preserved, invalidates,
  changes, argument, tests}` for every pass; `contracts()` exposes the table and
  `optimize()` refuses a pipeline stage whose contract is missing. Name/version pairs are
  unique and asserted by `testContractsDeclared`; the dump header prints the postcondition.
- `Report {passes, instructions_before/after, milliseconds}` and per-pass
  `PassStats {name, version, milliseconds, instructions_before/after, changed}`.
- `Options {level, verify_each_pass, dump_passes, dump}`.
- `print(program)` / `print(function)`: deterministic SSA dumps.

Every stage re-runs `langc::ssa::verify` when `verify_each_pass` is set (default), so a
pass that corrupts the IR fails at its own stage instead of the end of the pipeline. The
failure path also dumps the IR with `;; failed after <pass>`.

## Pipeline (O1)

| stage | version | what it does |
|---|---|---|
| sccp | m9.sccp.1 | sparse constant propagation over a monotone `Unknown`/`Constant`/`Overdefined` lattice (parameters are `Overdefined`), rewrites constant values and branches; no executable-edge tracking (deviation below) |
| constant-fold | m9.fold.1 | unary/binary/cast folding with trap preservation, constant branch folding |
| instruction-combine | m9.combine.1 | algebraic identities (`0+x`, `x+0`, `x-0`, `x*1`, `x*0`, boolean `eq/ne`); no reassociation or `neg(neg)` |
| cfg-prune | m9.cfg.1 | unreachable-block removal; a branch whose arms share a target is rejected by the verifier |
| cfg-merge | m9.cfg.2 | single-predecessor block merging with phi resolution; never merges the entry block or a self-referential phi |
| gvn | m9.gvn.1 | dominator-scoped value numbering for non-call expressions |
| dce | m9.dce.1 | dead-instruction elimination keeping may-trap instructions, calls, terminators and phi inputs |
| cfg-prune-final | m9.cfg.3 | final unreachable-block removal, distinct identity so dumps and failure text name the exact stage |

Trap preservation: folding never removes a potential trap. Integer overflow, division by
zero, `INT_MIN / -1`, `INT_MIN % -1`, and `INT_MIN` negation stay as operations and are
evaluated by the runtime helpers, exactly as at O0. DCE roots every may-trap instruction
(`Neg`, checked `Add`/`Subtract`/`Multiply`, `Divide`, `Remainder`, all calls) together
with everything it reads, so a trapping operation survives even when its result is dead.
`neg(neg x)` is deliberately not combined: doing so would hide the inner `INT_MIN` trap and
the inner negation can become dead code.

Phi handling: folding a branch drops the abandoned edge from the abandoned target's phis;
removing a block drops its incoming entries; merging a predecessor rewrites successor phi
edges to the surviving block. Block removal renumbers ids so `block.id == index`.

## CLI

- `--opt=O0|O1` (default `O0`), invalid values exit 2.
- `--dump-passes` prints `;; after <pass> (<version>)` plus the function IR to stderr.

## Verification

Unit coverage `tests/unit/ssa_opt_test.cpp` (registered as `langc_ssa_opt_tests`):
contract table completeness and unique identities, trap-preserving folding, SCCP
branch/block collapsing, `testInstructionCombineIdentities` for the implemented algebraic and constant-boolean identities
including a trap-capable `(1/0)*0`, DCE call retention plus `testDeadTrapsAllFamiliesSurvive`
for each may-trap family, dominator-scoped GVN (siblings not merged, dominated merged),
`testMergeKeepsLoopEntry`, verifier rejections with exact diagnostics (stale/empty predecessor
list, duplicate phi predecessor, duplicate value, out-of-range and duplicate block ids,
out-of-range destination, out-of-range operand), 200 generated CFGs verified before and after
each pass, O0 no-op, dump/stat reporting, determinism, printer format.

Behavioural differential `tests/m9/opt_differential.sh`: every M4 corpus program builds at
O0 and O1 and exits with the same status (including traps).

Measurements `reports/m9/opt_vs_baseline.tsv` (M8 baseline commit efcb244; clang 19.1.7
release, LLVM step pinned to `-O0`):

| workload | IR bytes O0 → O1 | executable bytes | exit status |
|---|---|---|---|
| bool_if | 531 → 355 | unchanged | 7 = 7 |
| neg_expr | 473 → 356 | 16232 → 15904 | 251 = 251 |
| neg_literal | 399 → 356 | 16232 → 15904 | 251 = 251 |
| neg_local | 399 → 356 | 16232 → 15904 | 251 = 251 |
| fold_chain (new) | 898 → 356 | 16232 → 15904 | 32 = 32 |
| const_branch (new) | 578 → 356 | unchanged | 11 = 11 |
| dup_expr (new) | 783 → 741 | unchanged | 9 = 9 |

Corpus programs that are already minimal (factorial, overflow, unary_min_trap, divzero,
unit) are unchanged; runtime is start-up dominated, so IR bytes and executable size are the
primary signals. `reports/m9/baseline_m8.tsv` holds the pre-M9 numbers.

## SCCP deviation: no executable-edge tracking

Spec 03 §9.1 asks SCCP for `Unknown`/`Constant`/`Overdefined` states *and* executable-edge
tracking. This implementation tracks values only, joining a phi over every incoming edge.

Semantic-equivalence argument: the value lattice is a conservative over-approximation of the
values reachable on any executable path, because joining over a superset of the executable
edges (all edges) can only lose precision, never add a constant that is not valid on every
path. Every rewrite requires state `Constant`, so a folded value or branch is constant on
every path that can reach it; folding therefore preserves behaviour, including traps (a
folded branch to a block containing a trap keeps that trap; an abandoned block is removed
only when unreachable). The deviation is therefore sound but less precise: a phi that is
constant only because one incoming edge is infeasible stays `Overdefined` and is not folded.
Precision is lost in a way that is visible in final IR: value-only SCCP cannot use the fact
that a branch condition it folded made one edge infeasible, so a downstream comparison whose
two operands become equal only on the surviving path stays `Overdefined`. `testSccpKeepsEdgelessComparisonBranch`
pins that limit: after `let c: bool = 3 < 4; let x = if c {1} else {2}; if x == 1 {...} else {...}`
the final IR keeps the comparison branch in two arms. The deviation is sound (precision-only)
but not free, and an executable-edge lattice would remove that branch. What the value lattice
still proves is exercised by `testSccpFoldsEqualArmPhi` (both diamond arms produce the same
constant, the phi is proven that constant, and the comparison and dead arm disappear) and
`testParamPhiIsNotFolded` (conservative join). `testRandomizedIrInvariants` exercises the
framework on generated CFGs.

## Limits (documented, not waived)

- No cross-function optimization and no memory/aggregate passes: the project SSA is scalar
  and control-flow only. Richer passes are M10.
- GVN covers expressions only (not loads), and never merges calls.
- SCCP merges edges conservatively (no edge-specific lattice), so a branch is folded only
  when its condition is constant in its own block. Blocks are not treated as executable
  edges, so a branch controlled by a parameter is never folded.
- Analysis invalidation is structural: predecessors are recomputed after CFG changes, and
  each pass recomputes the analyses it needs; there is no incremental cache to invalidate.

# M10a — optimizer extensions (implementation and evidence)

Scope: owner decision 2026-11-22 approved M10a (pass-manager extensions, post-dominators, loop
analysis, call graph and inlining budgets, O2 pipeline, ADCE, loop canonicalization, conservative
pure/non-trapping LICM, IV simplification, strength reduction, budgeted inlining, and SCCP
executable-edge tracking). M10b is deferred; see `reports/m10/TRACEABILITY.md`.

Base commit: `476198c` (M9 accepted). Environment: WSL2 Debian, gcc 14.2.0, clang 19.1.7; the
driver's LLVM step is pinned to `-O0`, so all measurements exclude LLVM optimization.

## Pipeline and contracts

`optimize()` runs a contract-checked stage list and verifies the program after every stage.
O1 keeps the accepted M9 stage list untouched (8 stages). All 15 M9 workloads reproduce their
`baseline_476198c.tsv` O1 IR sizes; O1 bytes are not golden-pinned by a gate check, so the claim is
size-level, not byte-level.
O2 adds the M10a passes (18 stages):

| # | Stage | Contract | Notes |
| --- | --- | --- | --- |
| 1 | sccp | `m10.sccp.2` | executable-edge lattice (M10a fix); O1 uses the same pass |
| 2 | constant-fold | `m9.fold.1` | trap-preserving |
| 3 | instruction-combine | `m9.combine.1` | identities only |
| 4 | cfg-prune | `m9.cfg.1` | unreachable blocks |
| 5 | cfg-merge | `m9.cfg.2` | single-predecessor merge with phi resolution |
| 6 | loop-canonicalize | `m10.loop.1` | preheader insertion on critical entry edges |
| 7 | licm | `m10.licm.1` | pure, non-trapping invariant casts only |
| 8 | iv-simplify | `m10.iv.1` | body-block ordered comparisons inside the proven IV range, `x-x`; `Eq`/`Ne` only when the range decides them (header and guard comparisons are never folded) |
| 9 | strength-reduce | `m10.sr.1` | bounded IV × constant → accumulator |
| 10 | gvn | `m9.gvn.1` | dominator-scoped CSE |
| 11 | adce | `m10.adce.1` | dead diamond elimination via post-dominators |
| 12 | dce | `m9.dce.1` | trap/call roots preserved, phi inputs marked |
| 13 | cfg-merge | `m9.cfg.2` | cleanup after ADCE/IV |
| 14 | inline | `m10.inline.1` | program level, budgeted |
| 15 | sccp | `m10.sccp.2` | expose inlined constants |
| 16 | constant-fold | `m9.fold.1` | |
| 17 | cfg-prune | `m9.cfg.1` | |
| 18 | cfg-prune-final | `m9.cfg.3` | |

`--opt=O0|O1|O2` selects the level (anything else exits 2 with
`langc: `--opt` must be O0, O1 or O2`); `--dump-passes` writes a deterministic dump with
`;; after <name> (<version>) … postcondition: …` per stage.

## Analysis and pass rules

- Post-dominators: reverse-post-order intersection; `post[b][b]` always true.
- Natural loops: a predecessor the header dominates is a back edge; members are the header plus all
  predecessors reachable from the latches.
- Preheaders: inserted only when the unique outside predecessor has more than one successor (a
  critical edge), so edges never gain predecessors speculatively.
- LICM: only `Cast` instructions whose operands are defined outside the loop; no arithmetic is
  hoisted because every integer arithmetic op is may-trap in this IR, and no load/store exists yet.
- Induction variables: single latch, single block header with a phi and a comparison guard against a
  constant, step > 0, increment in the latch; `ivSimplify` folds body comparisons only when the
  proven range decides them and never rewrites the guard itself.
- Strength reduction: `iv * K` with `init*K`, `end*K`, `step*K` and `end*K + step*K` all in `i32`
  becomes an accumulator phi plus one checked add.
- ADCE: dead diamonds where both arms are phi-free, contain only pure non-trapping instructions,
  their results are unused outside the arms, and both jump to a common post-dominating join.
- Inlining: call graph with recursive callees excluded; budget 40 callee instructions and 200 caller
  + callee instructions; general inlining requires at least two call sites; a single-call,
  single-block, phi-free wrapper is spliced in place when the call is in tail position. Callees with
  an entry-block phi are left alone (the split edge would need an extra incoming value), duplicate
  function names disable inlining (verification resolves the first definition, so a name-based
  splice could pick another body), and a refused inline leaves the caller value table untouched.
- SCCP: Unknown/Constant/Overdefined lattice with a monotone `edges[predecessor][arm]` set; phi merges
  consider only feasible edges; a branch whose condition is already constant when first scanned
  marks only its taken arm, while a condition that becomes constant later keeps both arms marked
  (sound, less precise). Jump successors are executable unconditionally; branch successors only
  through the marked arm.

## Evidence

- `reports/m10/checks.tsv` — full gate; `reports/m10/test_counts.tsv` — per-configuration ctest counts.
- `reports/m10/mutations.sh` — every M10a pass mutation turns `langc_ssa_opt_tests` red
  (edge tracking, preheader, LICM, IV, strength reduction, ADCE, inlining, tail splice, phi marking).
- `reports/m10/opt_differential.sh` + gate row — all 16 workloads exit identically at O0/O1/O2:
  trap status 132 preserved for `divzero`, `overflow`, `unary_min_trap`, `dead_overflow`,
  `dead_trap`, `double_neg`, and the normal `-5` return status 251 for `neg_expr`, `neg_literal`,
  `neg_local`.
- `reports/m10/baseline_476198c.tsv` (M9 baseline, 15 workloads) and `reports/m10/opt_vs_baseline.tsv`.

## Measurements (clang release, LLVM `-O0`, project IR bytes)

O2 matches O1 on 14 of 16 workloads and is worse on two (`double_neg` 549→599, `dup_expr`
741→827, the only workloads where inlining fires); no workload is reduced below its O1 size.
M9-era reductions are unchanged (`bool_if` 531→355, `fold_chain` 898→356, `neg_expr` 473→356).
O1 and O2 executables have identical sizes (byte-identical on the 14 workloads whose IR matches,
same-size but different bytes for `double_neg`/`dup_expr`); O0 executables differ in size on four
workloads (`neg_expr`, `neg_literal`, `neg_local`, `fold_chain`: 16232 vs 15904 bytes).

Negative result (recorded rather than hidden): the in-place tail splice expands a call into the
callee body, which grows project IR on `dup_expr` (8→13 instructions after `inline`) and
`double_neg` (4→5); `--dump-passes` rows for both are in `reports/m10/logs/`. The single-call-site
budget rule declines every other wrapper, so no other workload grows. There is no runtime or
binary-size benefit to show at this stage: the backend is `clang++ -O0` and the corpus has no loop
syntax, so the numbers are IR-shape evidence only. The inlining budget (two call sites, or a tail
wrapper) is deliberately conservative for that reason.

## Limits

- No memory, alias or aggregate optimization (M10b, deferred; `TRACEABILITY.md`).
- Loop and inlining evidence is IR-level fixtures; the source corpus cannot express loops.
- SCCP remains value-only per block; executable edges remove infeasible phi inputs but there is no
  path-sensitive value refinement inside a block.
- Dumps are after-stage snapshots, not per-pass logs within a stage.

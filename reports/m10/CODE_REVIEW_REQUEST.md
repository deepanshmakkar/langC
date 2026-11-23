# M10a independent review request (round 9)

Milestone: M10a — optimizer extensions at the emitted project-SSA boundary (owner decision
2026-11-22: M10a approved, M10b deferred, SCCP executable-edge tracking required inside M10a).

Base commit: `476198c` (M9 accepted). M10a is uncommitted.

## Diff under review

`reports/m10/M10.diff` is the frozen diff; its sha256 is in `reports/m10/M10.diff.sha256`.
Regenerate with:

```bash
git diff HEAD -- . ':(exclude)reports/m10/M10.diff' ':(exclude)reports/m10/M10.diff.sha256' \
    ':(exclude)reports/m10/checks.tsv' ':(exclude)reports/m10/test_counts.tsv' \
    ':(exclude)reports/m10/gate.out' > reports/m10/M10.diff
sha256sum reports/m10/M10.diff | cut -d' ' -f1 > reports/m10/M10.diff.sha256
```

The diff file and its hash are git-ignored (`.git/info/exclude`), so they can never be inside the
diff they describe, and the request no longer embeds a self-referential hash. The gate's own outputs
(`checks.tsv`, `test_counts.tsv`, `gate.out`, `logs/`) are excluded from the frozen diff as well,
because the gate rewrites them after the cut; they are committed separately and can be inspected in
the tree.

## Evidence

- `reports/m10/checks.tsv` — every gate check with expected/actual exit status.
- `reports/m10/test_counts.tsv` — ctest counts for gcc/clang debug/release/asan/ubsan/asan-ubsan.
- `reports/m10/logs/` — per-check logs (git-ignored, on disk).
- `reports/m10/mutations.sh` — mutation harness: each M10a pass mutation must turn the suite red.
- `reports/m10/opt_differential.sh` — O0/O1/O2 build and exit-status equality for every workload.
- `reports/m10/opt_vs_baseline.tsv` and `reports/m10/baseline_476198c.tsv` — measurements
  (clang 19.1.7 release, LLVM step pinned to `-O0`).
- `reports/m10/M10_IMPLEMENTATION.md` — pass rules, pipeline table, limits, negative results.
- `reports/m10/TRACEABILITY.md` — M10b deferral and the IR capabilities it needs.
- `research/DECISION_LOG.md` D06 — scope decision and rejected alternatives.

## Normative references

- `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md` (optimization and IR rules).
- `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80` (M10 gate).
- `SCOPE.md` §9.2 (milestone table) and §12 (owner decisions; M10a/M10b split).

## Focus for challenge (please verify independently, do not trust these claims)

1. SCCP edge tracking: monotonicity, feasibility of phi inputs, branch-arm marking, and the claim
   that `testSccpUsesExecutableEdges` fails when edge tracking is disabled.
2. Loop analysis and preheader insertion: critical-edge handling, phi predecessor rewriting, no
   insertion when the outside predecessor is unique and single-successor, dominance preserved.
3. LICM: only pure non-trapping `Cast` is hoisted; no trap motion; guard untouched.
4. IV simplification / strength reduction: range arithmetic, `i32` overflow, `INT_MIN`/`INT_MAX`
   boundaries, trap preservation (checked arithmetic must not be removed or reordered).
5. ADCE: post-dominance use, phi safety, no removal across observable traps or calls.
6. Inlining: value-id remapping, parameter binding, recursion exclusion, tail splice correctness,
   phi for multiple returns, budgets, and that no call is duplicated out of bounds.
7. O0/O1 behaviour preserved (O1 stage list unchanged from M9; O0 output byte-identical to the base).
8. Verifier strictness retained (no new pass may rely on malformed IR being accepted).
9. Evidence honesty: the inlining IR-growth negative result, IR-level-only loop/inlining evidence,
   and M10b traceability.
10. Scope: no IR-surface expansion, no source/frontend/sema/typed-IR changes, no spec edits, no M11.

Verdict format: `PASS` / `NEEDS_CHANGES` / `OWNER_BLOCKER` with per-finding severity, file:line,
spec reference, evidence, correction and acceptance check. `OWNER_BLOCKER` only for genuine owner
decisions, not ordinary defects.

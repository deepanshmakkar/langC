MILESTONE: M10a
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 1  MINOR: 3
FINDINGS: F1 src/ssa/opt.cpp:1937-1943,1957-1963; F2 src/ssa/opt.cpp:1776,1801-1805; F3 src/ssa/opt.cpp:1567,1577; F4 tests/unit/ssa_opt_test.cpp:1256-1305; F5 reports/m10/M10_IMPLEMENTATION.md:41
EVIDENCE: reports/m10/M10.diff(.sha256), reports/m10/checks.tsv, reports/m10/test_counts.tsv, reports/m10/logs/opt-mutations.log, reports/m10/logs/opt-o2-differential.log, reports/m10/M10_IMPLEMENTATION.md, reports/m10/TRACEABILITY.md, reports/m10/opt_vs_baseline.tsv, reports/m10/baseline_476198c.tsv, reports/m10/run_checks.sh

**F1 CRITICAL — inlining leaves successor phis bound to the pre-split block**
`src/ssa/opt.cpp:1937-1943` moves the caller's old terminator into the new `tail`/continuation block, but nothing retargets the *successor's* phi incoming from `block.id` to `continuation` before `block` is rewired to `Jump block_map[callee.entry]` (`:1957-1963`).
Repro (valid source, no loops): `fn f(x: i32)->i32{x+1} fn g(p:i32)->i32{let x = if p>0 {f(1)} else {3}; x} fn main()->i32{g(1)}` → O0/O1 rc 0 (run status 2), O2 rc 3 with stderr `langc: internal error: SSA phi has non-predecessor`; dump ends `;; failed after inline (m10.inline.1)` and shows the join phi still listing `[bb1: %v5]` while the edge comes from bb5. A second program (call inside an if arm, 2-call-site helper, internal-branch callee) fails identically. Spec 03: phi has one incoming per predecessor edge; violates the `m10.inline.1` postcondition (`src/ssa/opt.cpp:133-136`).
Correction: when splitting the tail, rewrite (or drop) `incoming.first == block.id` in `caller.blocks[old_terminator.target(s)].phis` to `continuation`.
Acceptance: regression fixture with a call in a branch arm whose join holds a phi — O0/O1/O2 all verify and produce the same status; disabling the repair must turn the suite red.

**F2 MAJOR — ADCE does not repair join phis**
`src/ssa/opt.cpp:1776` checks only post-dominance; the arms' phis are checked at `:1773-1775`, the join's phis never are; `:1801-1805` rewrites the branch to `Jump join`. Reproduced via the public `ssa::opt::optimize` API on verifier-accepted IR (4-block diamond, unused cast in each arm, join phis `{bb1:v1, bb2:v1}` from an outer value): `optimize threw: SSA phi predecessor count mismatch`, `;; failed after adce (m10.adce.1)`. Verifier-caught internal error, not a silent miscompile, but the pass contract claims "no phis".
Correction: skip when `join.phis` is non-empty (simplest), or drop the arm incomings if provably equal.
Acceptance: fixture with a join phi using outer values verifies after `optimize`; mutation of the guard turns the suite red.

**F3 MINOR — iv-simplify constant-comparison fold is dead code**
`src/ssa/opt.cpp:1567` only enters with `isComparison(inst.binary_op)`, then `:1577` calls `checkedBinary`, which handles Add/Sub/Mul/Div/Rem only and `default: return false` (`:384-408`). The branch can never fold. Contract text (`src/ssa/opt.cpp:107-113`) and the M10_IMPLEMENTATION iv row claim "constant compares".
Correction: call `comparison()` (as `constantFold` does) or delete the branch and the claim. Acceptance: fixture folding a constant comparison (or claim removed).

**F4 MINOR — test/mutation gap on the inline continuation path**
`tests/unit/ssa_opt_test.cpp:1232` and `:1256` only use call blocks ending in `Return`; no test (and no mutant in `reports/m10/mutations.sh`, whose `no-tail-inline` mutant only kills the fast path) covers a call block whose successor has a phi. This is why F1 shipped. Acceptance: F1's fixture plus a dedicated mutant.

**F5 MINOR — O1 byte-identity claim is size-evidenced only**
`reports/m10/M10_IMPLEMENTATION.md` states M9-era O1 output is unchanged. The 8-stage list is unchanged (`src/ssa/opt.cpp:2160-2169`) and all 15 O1 IR sizes match `reports/m10/baseline_476198c.tsv`, but sccp/compactBlocks changed and no gate check compares O1 bytes to a golden. Acceptance: byte-golden O1 check or a narrower claim.

Verified independently: frozen diff sha256 `0af34f37…9165346` matches `M10.diff.sha256` and a regeneration from the working tree (exclusions as stated); O0 branch in `optimize()` is byte-identical to `HEAD:src/ssa/opt.cpp`; 95/95 checks PASS, 9/9 mutation reds, 9×20 ctest counts, `opt-mutations.log` all `red rc=134`; O2 IR bytes reproduce the reported double_neg 549→599 and dup_expr 741→827; scope is clean (only the 5 expected files, no spec/frontend/sema edits); evidence honesty is good — the negative IR-growth result and IR-only loop/inline evidence are stated plainly, no runtime overclaim.

Limitations: differential scripts could not be re-run because `make_temp_directory()` (`src/driver/main.cpp:336`) writes `./.tmp` and the repo is read-only for this review (fails `langc: could not create a temporary build directory`, rc 3); `mutations.sh` edits `src/ssa/opt.cpp`, so its gate log was audited rather than replayed. F2's source-level reachability is unproven (frontend merge phis make `escapes` true); it is reachable through the public optimize API on verifier-valid IR, so it still needs the guard.
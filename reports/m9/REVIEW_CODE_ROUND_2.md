MILESTONE: M9
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 2  MINOR: 5
FINDINGS: M9-R2-1 .. M9-R2-7 (below)
EVIDENCE: reports/m9/M9.diff (sha256 527bb318…4cf4f7, matches regenerated diff, 2677 lines, base efcb244); independent builds/probes in /home/debianuser scratch; reports/m9/{checks.tsv,test_counts.tsv,opt_vs_baseline.tsv,baseline_m8.tsv,gate.out}

**Independently verified (no finding):**
- Frozen diff hash matches the regenerated `git diff HEAD -- . ':(exclude)reports/m9/M9.diff' ':(exclude)reports/m9/M9.diff.sha256'`.
- O0 LLVM IR is **byte-identical to M8** (efcb244 built via `git archive`) for all 9 corpus + 6 workload programs — stronger than `baseline_m8.tsv`'s size equality.
- All 12 trap probes exit 132 at O0 **and** O1 (dead/live INT_MIN negation, dead div/overflow, `INT_MIN/-1`, `INT_MIN%-1`, `(1/0)*0`, `(1/0)+0`, duplicate div, callee trap, dead phi with trapping incoming); `phi[param,const]` terminates and is not folded; parameter branch retained; dead comparison removed.
- SCCP join is monotone (Unknown bottom, params Overdefined, differing constants → Overdefined), so it terminates and only folds all-path constants. DCE roots cover every trapping op in this IR (BinaryOp has no shifts; UnaryOp only Negate). Phi marking cannot change behaviour (DCE adds no execution; unreachable blocks are removed first). `constantFold`/`sccp` skip phi-edge removal when the surviving edge is the only one; `compactBlocks` remap is injective, so no pass can create a same-target branch, and the builder (`src/mir/mir.cpp:259-282`) never emits one — the new check rejects no real IR.
- `src/ssa/opt.cpp:476-495` Unary branch performs a dead full-program scan (`(void)source;` at :494) and can never fire (`SsaInst` has no bitwise/logical-not node) — waste, not unsoundness.

---

**M9-R2-1 — MAJOR — round-1 review artifact is missing**
`reports/m9/REVIEW_CODE_ROUND_1.md` does not exist; `reports/m9/CODE_REVIEW_REQUEST.md:5` and `reports/m9/FIXES_CODE_ROUND_1.md:3` both cite it. Spec/process: `AGENTS.md:21` (save the full review result under `reports/<milestone>/`). Evidence: `ls reports/m9`; `find reports/m9 -type f | grep -i 'review|round'` returns only the request and the fixes doc. Consequence: the F1–F7 mapping cannot be checked against the original findings, including which 3 CRITICAL items were alleged.
Correction: save the round-1 review verbatim (or a pointer to the external verdict record) as `reports/m9/REVIEW_CODE_ROUND_1.md`; if genuinely lost, record that explicitly and re-derive the F1–F7 mapping from the round-1 probe list.
Acceptance: the file exists, is referenced from the round-2 request, and its findings map one-to-one onto `FIXES_CODE_ROUND_1.md`.

**M9-R2-2 — MAJOR — randomized IR invariant tests are absent**
The M9 gate is `"verifier before/after every pass; randomized IR invariant tests; optimized/unoptimized differential execution; ..."` (`spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:74`). `grep -rn 'random\|mt19937\|uniform_int' tests/unit tests/m9` returns nothing; `reports/m9/checks.tsv` / `run_checks.sh` have no invariant/mutation/fuzz row for SSA (the only fuzz row is the frontend M2 smoke). Fixed-shape unit tests plus a 15-program differential do not cover the verdict's assertion "no pass can create IR that fails verify". This is the one gate item that would catch a future pass leaving `predecessors`/phi edges stale — see M9-R2-5.
Correction: add a deterministic-seeded generator of valid SSA (random CFG shapes, phi placement, constants/params, run `verify` before/after each pass with `verify_each_pass=true`) plus simple mutations that the verifier must reject; wire it as a checks.tsv row.
Acceptance: new gate row PASS with seed and iteration count logged under `reports/m9/logs/`, 0 verifier failures on generated IR and 100% rejection of the mutation set.

**M9-R2-3 — MINOR — `PassContract` does not model the contract required by 03 §8**
`include/langc/ssa/opt.h:14-22` declares only name/version/preconditions/invalidates/changes/argument. 03 §8 (lines 258-270) requires preserved analyses, postconditions, semantic-preservation argument and unit/golden/differential tests. `argument` is never read (`grep -rn '\.argument' src include tests` → no `PassContract` use), and `testContractsDeclared` (`tests/unit/ssa_opt_test.cpp:212-221`) only asserts non-empty strings. The contract table is therefore documentation, not an enforced model.
Correction: add postconditions/preserved/tests fields, populate them, assert them in `testContractsDeclared`, and print the postcondition in the `--dump-passes` header (or record an explicit contract→test traceability table in `M9_IMPLEMENTATION.md`).
Acceptance: every 03 §8 item is non-empty per contract and asserted; the dump header carries the semantic argument/postcondition or the doc maps each contract to its tests.

**M9-R2-4 — MINOR — instruction-combine contract and docs advertise rewrites that do not exist; dead scan**
`src/ssa/opt.cpp:36-39` advertises `x|0, x^0, !!x, double negation`; the IR cannot express the first three (sema `BinaryOp` has no bitwise ops, `UnaryOp` only `Negate`) and double negation is deliberately skipped (`src/ssa/opt.cpp:490-493`). `M9_IMPLEMENTATION.md:36` lists `neg(neg x)` as implemented while `:47` says it is not. The Unary branch at `src/ssa/opt.cpp:481-494` computes `source` by scanning every block/instruction and discards it — dead O(n²) work.
Correction: delete the Unary branch and its scan; make the contract text list only enforced identities; drop the `neg(neg x)` doc row.
Acceptance: contract text matches the `Identity` set covered by tests; no `(void)` computation in the pass; unit suite green.

**M9-R2-5 — MINOR — verifier no longer validates the cached predecessor list; duplicate phi predicates accepted**
`src/ssa/ssa.cpp:258-264` computes local `predecessors` and `:307`/`:314-315` use it, but nothing compares `SsaBlock::predecessors`, which `dominators()` (`src/ssa/opt.cpp:118`) and `mergeBlocks()` (`src/ssa/opt.cpp:728`) consume. All current passes call `recomputePredecessors` (`src/ssa/opt.cpp:83`; call sites 230, 471, 718, 733, 878), so this is latent, not a live miscompile. Separately, the phi check tests only count and membership, so `[A:x, A:y]` with predecessors `[A,B]` passes despite 03 §6 requiring rejection of missing/extra edge inputs.
Correction: assert the cached list equals the computed edges in `verify` (or remove the field and recompute in `dominators`/`mergeBlocks`); require unique phi predecessor ids.
Acceptance: two negative unit tests (stale `predecessors`; duplicate phi predicate) throw the verifier error, while the builder and all 15 programs still verify.

**M9-R2-6 — MINOR — SCCP omits the executable-edge tracking mandated by 03 §9.1**
`src/ssa/opt.cpp:557-580` states "Edges are not tracked separately in this scalar MVP IR"; `M9_IMPLEMENTATION.md:91-95` documents the limit. 03 §9.1 requires `Unknown`/`Constant`/`Overdefined` **and** executable-edge tracking, with a written semantic-equivalence argument plus the same tests for any replacement. The implementation is sound and only under-folds; in structured-if IR the folded join ends with one predecessor and `mergeBlocks` resolves the phi anyway, so there is no observed behaviour difference — but the deviation has neither the required argument nor a differential case.
Correction: track edge executability (mark edges on constant branches, join only executable phi inputs) and add a test where a phi becomes constant only because one edge is infeasible; or write the 03 §9.1 equivalence argument and record the deviation as a traceability item.
Acceptance: a new unit test observes SCCP folding an infeasible-edge phi at O1, or an owner-visible deviation entry with argument + test.

**M9-R2-7 — MINOR — documentation/evidence contradictions, and indistinguishable stage identities**
`M9_IMPLEMENTATION.md:80` reports `dup_expr` 783 → 635 while `reports/m9/opt_vs_baseline.tsv:15` is `dup_expr  783  741  16264  16264  5  4  9  9`. The pipeline table (`:33-41`) has 7 rows but `src/ssa/opt.cpp:1124-1134` has 8 stages with three `cfg-simplify` entries sharing name/version `m9.cfg.1`; my dump prints `;; after cfg-simplify (m9.cfg.1)` three times, and the failure line `;; failed after cfg-simplify` cannot say which invocation failed (03 §8 "name and stable version identifier").
Correction: correct the numbers to the measured ones; give the three CFG stages distinct names/versions (e.g. `m9.cfg.1` remove-unreachable, `m9.cfg.2` merge-blocks) and print that in dump/failure text.
Acceptance: doc numbers equal the tsv; `--dump-passes` yields 8 uniquely identifiable stage headers; determinism test updated.

---

**Suggestions (non-blocking):** `tests/unit/ssa_opt_test.cpp:469` builds a same-target branch that `src/ssa/ssa.cpp:492` now rejects — switch to a distinct-target fixture or assert the rejection. `verify(program)` sits inside the per-function loop (`src/ssa/opt.cpp:1136-1178`), so each stage performs `F` full-program verifications; verify once after the loop per stage. `Report::milliseconds` is never surfaced (`main.cpp` discards the report); the only test asserts `>= 0.0` (`tests/unit/ssa_opt_test.cpp:442`). `--opt`/`--dump-passes` are listed under "Commands:" (`src/driver/main.cpp:100-105`). `tests/m9/opt_differential.sh:21-33` does not timeout the produced binaries. `measure_opt.sh` should byte-diff O0 against M8 — I did, and it matches.

**Reviewer note:** no repository files were modified. Verdict is NEEDS_CHANGES on evidence/contract gaps only; the optimizer itself showed no trap loss, wrong fold or O0 drift in any probe.

Skipped: full 9-configuration gate replay and a source-level same-target-branch program (the builder cannot emit one; checked `lowerIf` and the verifier directly). Risk: the two MAJOR items are process/evidence gaps, not code defects — but they are exactly what the M9 gate text and AGENTS.md require, so PASS is not supportable yet.
**MILESTONE: M10a**
**VERDICT: NEEDS_CHANGES**
**CRITICAL: 1  MAJOR: 1  MINOR: 2**
**FINDINGS:** R4-C1 (`src/ssa/opt.cpp:1704`, `:1674-1682`), R4-M1 (`reports/m10/M10_IMPLEMENTATION.md:80-88`, `reports/m10/FIXES_CODE_ROUND_3.md:9`), R4-m1 (`reports/m10/M10_IMPLEMENTATION.md:78`), R4-m2 (`src/ssa/opt.cpp:125`)

---

## R4-C1 — strengthReduce emits a trapping accumulator for a self-loop header (verifier-accepted wrong IR)

**Severity:** CRITICAL. **File:** `src/ssa/opt.cpp:1704` (`function.blocks[induction.latch].instructions.push_back(add);`), proof at `:1674-1682`, `findInduction` at `:1358`.
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:288` ("Strength reduction | Induction/range proof | Preserve checked overflow, shift traps and exact integer widths"), `:317`, `:207`.

`findInduction` accepts any single-latch loop, including one where `latch == header` (a header that branches to itself). `strengthReduce` then appends the accumulator `add acc, step*K` to `induction.latch` — i.e. into the header, so it runs on the *guard-failing* iteration too — while the overflow proof only covers `init*K`, `upper*K`, `step*K` and `end_product + step_scale = (upper+step)*K`. The header executes once more with `iv == upper + step == upper + 2*step`, giving a value the proof never bounded.

**Probe** (compiled in a scratch copy against `liblangc_ssa.a`, nothing written to the repo): function `f`, block0 `{const 0; const 2; const 1000000000; jump bb1}`, bb1 `%v1 = phi i32 [bb0: %v0] [bb1: %v2]`, `%v2 = add %v1, 1`, `%v3 = mul %v1, 1000000000`, `%v4 = lt %v1, 2`, `branch %v4, bb1, bb2`, bb2 `return %v3`.
```
input IR passes verifier
before O2: returns 2000000000
stages=18 instr 8 -> 9
after O2: verifier accepts
after O2: TRAP add overflow 2000000000 + 1000000000
bb1 (preds bb0 bb1):
  %v1 = phi i32 [bb0: %v0] [bb1: %v2]
  %v8 = phi i32 [bb0: %v0] [bb1: %v11]
  %v10 = add %v8, %v6          <- i32 2e9 + 1e9, no wrap check
bb2 (preds bb1):
  return %v8                    <- 3e9, not the input's 2e9
```
So O2 introduces a trap *and* a wrong return value in IR that `langc::ssa::verify` accepts; the `m10.sr.1` postcondition (`src/ssa/opt.cpp:117` "the replacement add cannot overflow") is violated.

**Correction:** reject `induction.latch == induction.header` in `findInduction`/`strengthReduce` (nothing is gained: the header is skipped by `ivSimplify` and the acc/mul split is moot there), or add an extra `step*K` term to the bound whenever the add lands in a block that also holds the guard. Keep the postcondition text truthful in either case.

**Acceptance check:** new unit test with the fixture above asserting the multiply is *not* replaced (or that the accumulator bound covers `upper + 2*step`), plus mutant `sr-self-loop-header` (the new guard forced off) red and the existing 16 mutants still red.

---

## R4-M1 — the "negative result" paragraph contradicts the evidence table it cites

**Severity:** MAJOR. **File:** `reports/m10/M10_IMPLEMENTATION.md:80-88`; `reports/m10/FIXES_CODE_ROUND_3.md:9`.
**Spec:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80` ("each pass has isolated tests, correctness argument, benchmark before/after and explicit limitations"), `SCOPE.md` §12 (no overclaiming).

Three statements disagree with `reports/m10/opt_vs_baseline.tsv`:
1. `:82-84` "inlining grows project IR on three workloads — … `inline_phi` 842→918 — because … in `inline_phi` at two call sites, so the body is duplicated". The TSV row is `inline_phi 842 842 842`, and `--dump-passes` on the current tree shows `after inline (m10.inline.1) 10 -> 10` — inlining no longer fires there at all (one call site, not a tail wrapper, so the round-3 `only_tail` rule declines). The stated mechanism is obsolete.
2. `:80` "Executable sizes and exit statuses are identical across levels" — exit statuses are identical, but executable sizes are not: `neg_expr`, `neg_literal`, `neg_local`, `fold_chain` are `exe_o0 = 16232` vs `exe_o1 = exe_o2 = 15904` (O1==O2 is identical; O0 is not).
3. `FIXES_CODE_ROUND_3.md:9` claims "comment and `M10_IMPLEMENTATION.md` aligned" for the m1 fix — the paragraph was not updated.

The real growth is the in-place tail splice, which I measured: `dup_expr` `after inline 8 -> 13` (741→827), `double_neg` `after inline 4 -> 5` (549→599); both are call-free at source, so "a two-instruction callee replaces a single call line" is not the whole story either.

**Correction:** regenerate the paragraph from `opt_vs_baseline.tsv` (14 of 16, growth only on `double_neg`/`dup_expr` via the tail splice, no `inline_phi` growth), and drop or reword the executable-size sentence to "O1 and O2 produce identical executables; O0 differs on four workloads".

**Acceptance check:** every number in `M10_IMPLEMENTATION.md:76-88` appears verbatim in `opt_vs_baseline.tsv`, and each IR-growth attribution is backed by a `--dump-passes` row recorded in `reports/m10/logs/`.

---

## R4-m1 — wrong workload count in the same paragraph

**Severity:** MINOR. **File:** `reports/m10/M10_IMPLEMENTATION.md:78`.
**Probe:** recomputed from `opt_vs_baseline.tsv`: O2 better on 0, equal on 14, worse on 2 (`double_neg` 549→599, `dup_expr` 741→827) → 14 of 16, not "13 of 16".
**Correction:** state 14 of 16 (0 better, 14 equal, 2 worse).
**Acceptance check:** the sentence matches a recount of the TSV.

---

## R4-m2 — ADCE postcondition text describes the opposite condition

**Severity:** MINOR. **File:** `src/ssa/opt.cpp:125`.
**Spec:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80` (correctness argument per pass).
The contract string is `"the branch arms are dead: no effects, results used outside"`; `adce` actually requires arms whose results are *not* used outside (`valueUsedOutside` → `!escapes`). It is user-visible through `--dump-passes` (`postcondition: the branch arms are dead: no effects, results used outside`).
**Correction:** "…no effects, results not used outside the arms".
**Acceptance check:** `--dump-passes` prints the corrected text; `testContractsDeclared`/`check-contract` stay green.

---

## Verified clean (round-4 evidence)

- **Hash/tree:** `git diff 476198c -- src include tests research reports` minus the 6 excluded gate artifacts = sha256 `04f448251aef71f1c9dd0c111d916458bea441f6f44832c03cb18cf98cec5c22`, byte-identical to `reports/m10/M10.diff` and `.sha256`; `git diff` unstaged empty; 25 staged paths = exactly the 5 code/research files + `reports/m10/`. No `spec/` or `SCOPE.md` edit, no M11 artifacts, `opt.h` change is only `enum class Level { O0, O1, O2 }`.
- **Independent build/ctest:** scratch copy, `cmake --preset debug` + build rc 0, `ctest` 20/20 (`100% tests passed, 0 tests failed out of 20`). `test_counts.tsv`/`gate.out` claims consistent (`checks.tsv` 95 rows, only the two intended rc=2 rows non-zero).
- **Mutants real:** ran `reports/m10/mutations.sh` independently — all 16 red (rc 134), 0 failures, `opt.cpp` restored byte-identically, suite green after restore.
- **R3 C1/M1/m1 pinned by name:** `no-eq-ne-range` → `ssa_opt_test.cpp:1307 Assertion 'equal_survived' failed` (`testIvKeepsEqNeInteriorConstant`); `no-unreachable-callee-guard` → `SSA use of undefined value`; `no-single-site-tail-requirement` → `ssa_opt_test.cpp:1366 Assertion 'call_left' failed` (`testSingleSiteNonTailNotInlined`); `no-branch-phi-retarget` → `SSA phi has non-predecessor`. `no-iv-header-guard`, `no-adce-join-phi-guard`, `no-phi-marking-dce` also red.
- **Eq/Ne rule (task item 3): correct.** `compareRange` (`src/ssa/opt.cpp:1528`) reads `low/high` per operand order (`iv_left`) and answers true iff `low == high == c`, false iff `c < low || c > high`, unknown otherwise — sound and order-independent (`Eq` symmetric, `Ne` the complement). Ordered operators correctly require `at_low == at_high`, which is valid because `iv` is monotone over `[low, high]` with `step > 0`. `findInduction` (`:1358`) bounds are inclusive (`Less` → `bound-1`, `LessEqual`/`Equal` → `bound`, reject `init > upper`) and `upper` is `int64_t`, so `INT_MIN - 1` cannot wrap. Coverage limitation only: the guard is recognised solely with the IV on the left (`guard->lhs == phi.dest`), so `c > iv` guards are simply not optimized.
- **Attacks that found nothing:** SCCP lattice/edge monotonicity (`edges[]`/`executed[]` only ever set true, facts only join upward, traps evaluated to Overdefined, rewrite skips blocks that never became executed); phi/predecessor repair after `sccp`, `mergeBlocks`, `compactBlocks`, `inline`; trap ordering and checked arithmetic in `checkedBinary`, `constantFold`, `InstructionCombine` identities; i32 overflow in IV/strength reduction in the normal (non-self-loop) shape, where the latch add runs exactly `init..upper`; inlining remapping/recursion/budgets/continuation retargeting (also `no-inline-phi-retarget` red); LICM cast-only placement; ADCE post-dominance plus the join-phi and escaping-result guards.
- **Dropped candidate:** `sccp`'s `executed[function.entry] = true` would write out of bounds for a block-less function, but `langc::ssa::verify` rejects those (`src/ssa/ssa.cpp:242-243 "SSA function has no blocks"`) and the tests' `declaration()` helper builds a one-block function, so it is not reachable under the documented contract (defensive `if (function.blocks.empty()) continue;` in `optimize` would still be cheap insurance).
- **Evidence honesty otherwise good:** no runtime/binary-size benefit claimed, inlining budget and IR-shape-only framing stated, O1 claim narrowed to IR *sizes* (15/16 reproduce M9 sizes; `dup_expr` 741 vs 783 disclosed), inlining negative result recorded rather than hidden. The two evidence defects are R4-M1/R4-m1.

---

**EVIDENCE:** `reports/m10/{M10.diff,M10.diff.sha256,checks.tsv,test_counts.tsv,gate.out,opt_vs_baseline.tsv,mutations.sh,opt_differential.sh,M10_IMPLEMENTATION.md,TRACEABILITY.md,FIXES_CODE_ROUND_3.md,REVIEW_CODE_ROUND_3.md}`; probe result and `--dump-passes` captures reproduced locally in a scratch copy (`/home/debianuser/w`, outside the repository); spec refs `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:207,280,287,288,310,316,317,318` and `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80`; `SCOPE.md` §9.2/§12.

---

Not checked: the 8 non-debug configurations were not rebuilt (only `gcc-debug` ctest re-run; the other `test_counts.tsv` rows were read, not reproduced), and the opt/differential runtimes in `opt_vs_baseline.tsv` were not re-measured — my numbers come from the recorded TSV plus my own IR/`--dump-passes` runs. Risk to the owner: R4-C1 is only reachable through hand-built IR today (the source language has no loop syntax), but it is a verifier-accepted miscompile from a shipped M10a pass and the fix is a one-line guard.
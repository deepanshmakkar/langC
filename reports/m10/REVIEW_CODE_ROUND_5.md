MILESTONE: M10a
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 1  MINOR: 3
FINDINGS: R5-C1, R5-M1, R5-m1, R5-m2, R5-m3
EVIDENCE: reports/m10/M10.diff, reports/m10/M10.diff.sha256, reports/m10/M10_IMPLEMENTATION.md, reports/m10/checks.tsv, reports/m10/test_counts.tsv, reports/m10/gate.out, reports/m10/logs/, reports/m10/mutations.sh, reports/m10/opt_vs_baseline.tsv, reports/m10/baseline_476198c.tsv, reports/m10/workloads/, reports/m10/REVIEW_CODE_ROUND_1..4.md, reports/m10/FIXES_CODE_ROUND_1..4.md, reports/m10/TRACEABILITY.md, research/DECISION_LOG.md.

Verified first: `reports/m10/M10.diff` sha256 is `fce485e0d3a2380274114a4274dcbddd4c41d6d4dbdb6d987c5be0d966dc782a`, matching `M10.diff.sha256`; a regenerated `git diff HEAD` excluding the gate outputs is identical. HEAD is `476198c`; changed paths are only `include/langc/ssa/opt.h`, `src/ssa/opt.cpp`, `src/driver/main.cpp`, `tests/unit/ssa_opt_test.cpp`, `research/DECISION_LOG.md`, and `reports/m10/`; no spec edits, no M11. `checks.tsv` has 95 PASS/0 FAIL; `test_counts.tsv` covers 9 configurations × 20 ctest tests; all 17 mutants are red, including `sr-self-loop-header`; the `dup_expr`/`double_neg` dumps show 8→13 and 4→5 after inline. The R4 fixes are pinned: self-loop strength reduction is skipped and tested, all measurement numbers appear verbatim in `opt_vs_baseline.tsv` (14/16 equal, `double_neg` 549→599, `dup_expr` 741→827, O1/O2 identical executables, O0 differs on the stated four at 16232 vs 15904), and the ADCE text now says “results not used outside the arms.” No runtime or binary-size overclaim was found; loop/inlining evidence is labelled IR-level, and the negative inline result is preserved. All source-level O0/O1/O2 probes matched; the defects below require hand-built, verifier-accepted SSA that the source frontend cannot express.

### R5-C1 — CRITICAL — duplicate function names are resolved inconsistently, silently changing the chosen callee
File:line: `src/ssa/opt.cpp:2019-2024` (inline index is last-wins) and `src/ssa/opt.cpp:1830-1838` (`inlineOneCall` matches the call by `call.callee == callee.name`), against `src/ssa/ssa.cpp:236-239` (the verifier’s map is first-wins and does not reject duplicate names). Spec: `03_IR_AND_OPTIMIZATION_SPEC.md:318` requires inlining to preserve semantics; the name/declaration rule is E0202 at source level.

Probe: a verifier-valid program with two functions both named `f`: `f1(x) = x > 0 ? x + 1 : x - 1` (4 blocks) and `f2(x) = x * 2` (1 block), plus `main = f(3)`. `ssa::verify` prints OK for both O1 and O2. O1 leaves the call and returns 4. O2’s `inlineFunctions` index points at `f2`; `f1` has zero sites and is not a tail wrapper, so it is skipped; `f2` has one site and is a tail wrapper, so it is tail-spliced into `main`; O2’s `main` becomes `const 3; const 2; const 6` and verifies OK. After deleting the duplicate `f` definitions only to make the module linkable, O1 runs to 4 and O2 runs to 6. This is a silent wrong result on a verifier-accepted program, caused by the optimizer choosing the last duplicate while verification resolves the first.

Correction: reject duplicate function names in verification, or—within the M10a changed-file scope—make `inlineFunctions` detect `index.size() != program.functions.size()` and skip inlining, and/or resolve every call by the same canonical index used by `verify` rather than by name. Do not let `inlineOneCall` match a call to a different same-named function.

Acceptance: add a duplicate-name regression to `tests/unit/ssa_opt_test.cpp`; the probe must either be rejected with an explicit duplicate-function diagnostic or produce O2 main equivalent to O1 (call remains, result 4), never 6; mutate the duplicate guard and the test must fail.

### R5-M1 — MAJOR — inlining a callee whose entry block has phis emits an invalid predecessor count
File:line: `src/ssa/opt.cpp:1904-1922` clones every callee phi with `{block_map[incoming.first], mapped(incoming.second)}` but never adds the split block as an incoming predecessor for `callee.entry`. `inlineOneCall`/`inlineFunctions` (`src/ssa/opt.cpp:1828-1840`, `2019-2100`) only reject entry phis on the single-block tail path; the general path has no guard. Spec: `03_IR_AND_OPTIMIZATION_SPEC.md:25` (one designated entry block) and the verifier’s phi rule; the inlining contract requires an equivalent body.

Probe: a verifier-valid `spin` with `result = Unit`, entry block 0, a single phi `%v0 = phi i32 [ 0: %v0 ]`, `const.i32 %v1 = 7`, `Jump 0`, predecessors `{0}`; `main` has two `call spin` instructions with `dest = kNoValue` and `Return unit`. `verify` prints OK; `optimize` at O2 with `verify_each_pass` throws exactly `SSA phi predecessor count mismatch`; the dump says `;; failed after inline (m10.inline.1)`. Source cannot express loops, but this is verifier-accepted IR and a compiler crash.

Correction: in `inlineOneCall` (or before selecting the callee), skip a callee whose `callee.blocks[callee.entry].phis` is non-empty; alternatively add the split edge with a properly defined incoming value, which is not generally available, so skipping is the sound fix. Add `testInlineSkipsEntryPhi` asserting O2 completes, verifies, and leaves the calls.

Acceptance: the probe above optimizes without throwing and verifies; a mutation removing the entry-phi guard makes the test fail.

### R5-m1 — MINOR — loop-canonicalize postcondition is broader than the implementation
File:line: `src/ssa/opt.cpp:93-95` claims “every natural loop has a unique outside predecessor,” but `src/ssa/opt.cpp:1284-1287` skips every loop with `outside.size() != 1`; loops with zero or multiple outside predecessors remain non-unique. Later LICM/IV/strength-reduction call `loopPreheader` and skip when `outside.size() != 1`, so this is a contract-text defect, not wrong IR. Spec: M10 gate `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80` requires each pass to state explicit limitations.

Correction: amend the postcondition to “natural loops with a single outside predecessor are canonicalized; loops with zero or multiple outside predecessors are left unchanged,” and add a negative test for a loop with multiple outside predecessors asserting no preheader is inserted and downstream passes skip.

Acceptance: contract text matches the code; the new test passes; no downstream rewrite on the multi-outside loop.

### R5-m2 — MINOR — SCCP contract/docs overstate executable-edge precision
File:line: `src/ssa/opt.cpp:35` says “a branch on a proven constant marks only its taken edge,” and `reports/m10/M10_IMPLEMENTATION.md:64` says “a constant branch marks only its taken arm.” When the condition is `Unknown` at the first scan, the implementation marks both arms; edges are monotone and never retracted, so a condition that becomes `Constant` later leaves both edge bits set. The final branch still jumps only the taken target and `dropPhiIncoming` removes the dead phi input, so this is sound; the prose is false for the late-constant case. Spec: `03_IR_AND_OPTIMIZATION_SPEC.md:310` requires executable-edge tracking without discarding possible traps.

Correction: qualify the statement as “a branch whose condition is already constant when first scanned marks only the taken edge”; document that a condition becoming constant later leaves both edges marked until the final fold. Add a test with a late-known condition confirming the folded CFG and verification.

Acceptance: code comment and implementation doc agree with the observed edge behavior; test passes.

### R5-m3 — MINOR — a refused inline still appends unused caller values
File:line: `src/ssa/opt.cpp:1842-1853` allocates the remap and appends every unmapped callee value to `caller.values` before the `if (only_tail) return false;` at `1891` (and before the `returns.empty()` refusal). A single-site non-tail callee therefore leaves unused values in `caller.values` even though nothing was inlined. No semantic effect and verification accepts it, but it grows the value table and contradicts the “no change on refusal” expectation.

Correction: decide the tail/general path before allocating, or record the old size and `caller.values.resize(old_size)` on every `return false` after allocation. Add a test using the existing single-site non-tail fixture that asserts `caller.values.size()` is unchanged after a refused inline.

Acceptance: test passes; no new values on refusal; all existing inlining tests remain green.
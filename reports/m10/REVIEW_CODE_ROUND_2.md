**MILESTONE: M10a**
**VERDICT: NEEDS_CHANGES**
**CRITICAL: 1  MAJOR: 1  MINOR: 2**
**FINDINGS:** F1 `src/ssa/opt.cpp:1582,1603` (CRITICAL) · F2 `src/ssa/opt.cpp:1936-1945` + `:1903-1909` (MAJOR) · F3 `src/ssa/opt.cpp:112-113` (MINOR) · F4 `tests/unit/ssa_opt_test.cpp:1232-1268` vs `src/ssa/opt.cpp:1959-1965` (MINOR)
**EVIDENCE:** `reports/m10/M10.diff`, `reports/m10/M10.diff.sha256`, `reports/m10/checks.tsv`, `reports/m10/test_counts.tsv`, `reports/m10/mutations.sh`, `reports/m10/opt_differential.sh`, `reports/m10/opt_vs_baseline.tsv`, `reports/m10/baseline_476198c.tsv`, `reports/m10/M10_IMPLEMENTATION.md`, `reports/m10/logs/`; probes built from the frozen tree in an out-of-repo scratch copy (no repo writes).

---

### F1 — CRITICAL — iv-simplify folds the loop header out of range → silent wrong code
`src/ssa/opt.cpp:1582` (`if (!loop.members[index]) continue;`) / `:1603` (`compareRange(inst.binary_op, induction.lower, induction.upper, …)`); contract `src/ssa/opt.cpp:110-113`; spec `03_IR_AND_OPTIMIZATION_SPEC.md` (optimization preserves program semantics), `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80`.

`loop.members` includes the header, and the header executes one final time with `iv = upper + step` before the guard takes the exit edge. Any header-defined value compared against `iv` is therefore folded over a range that does not hold on the exiting path. The only guard is `inst.dest != guard_condition`, which protects the guard itself, not other header comparisons.

Probe (built against the reviewed tree, O2 with `verify_each_pass`):
```
bb1: %v2 = phi i32 [bb0: 0] [bb2: %v6]
     %v3 = const.i32 10 ; %v4 = lt %v2, %v3      ; guard
     %v9 = const.i32 9  ; %v5 = le %v2, %v9      ; used by exit
     branch %v4, bb2, bb3
bb3: return %v5
```
Before: exit is at `%v2 = 10`, so `%v5 = (10 <= 9) = false`. After O2: `%v5 = const.bool true`, `verify()` passes, function returns `true`. Silent miscompile; a `verify()`-only test cannot see it.

Correction: fold only in blocks that are dominated by the header and are not the header — i.e. `if (index == induction.header || !dom[induction.header][index]) continue;` (a block dominated by the header is only entered through the guard with `iv ∈ [lower, upper]`; the header is entered once with `upper + step`). Keep the `inst.dest != guard_condition` exclusion. Equal-guard loops (`upper = bound`) need the same restriction, not a special case.

Acceptance check: the probe above must keep `%v5 = le %v2, %v9` and return `false`; `testIvSimplifiesBoundedComparison` (body-block fold) must stay green; add a regression test asserting the header comparison is not folded while the exit value is still the comparison.

### F2 — MAJOR — inlining a callee that never returns leaves `call.dest` undefined (optimizer throws)
`src/ssa/opt.cpp:1936-1945` (phi created only `if (!phi.incoming.empty())` from `returns`, which is filled at `:1903-1909`); spec `03_IR_AND_OPTIMIZATION_SPEC.md` (IR well-formedness/dominance), `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:76-80` (verify after every stage).

A verifier-valid callee whose blocks never `Return` (e.g. a self-loop with a may-trap `add`, which `dce` keeps) contributes no `returns` entry. `call.dest` keeps no definition, while the split tail still uses it:

```
spin(x: i32) -> i32 { bb0: %v1 = add %v0, %v0 ; jump bb0 }
calls_spin() -> i32 { %v4 = const.i32 1 ; %v1 = call spin(%v4) ; %v2 = call spin(%v4)
                      %v3 = add %v1, %v2 ; return %v3 }
```
`O2` throws `SSA use of undefined value` from the post-`inline` verification (`;; failed after inline (m10.inline.1)` would be the dump). Note the callee must have ≥1 live instruction; with an empty callee the budget's `size == 0` guard hides the bug.

Correction: bail out before rewriting the caller block when the callee cannot return — `if (call.dest != kNoValue && returns.empty()) return false;` (known right after the clone loop), or terminate the tail with `Unreachable` and drop the value uses. Do not append a phi with zero incoming.

Acceptance check: the probe program above must optimize to verifier-valid IR (call left in place, or IR equivalent); add a test with a non-returning, may-trap callee at two call sites.

### F3 — MINOR — contract text contradicts the code and the reproduced behaviour
`src/ssa/opt.cpp:112-113`: "It also folds x-x to 0 and **constant comparisons**. Ranges are derived from the guard, so **no comparison is folded outside the range the guard proves**." The constant-compare fold was removed for round-1 F3, and F1 shows the second sentence is false. The declared postcondition ("folded comparisons hold on every executed iteration") is exactly what F1 violates, so the contract check gives false comfort.

Correction: drop "and constant comparisons", and after the F1 fix state the restriction ("only in blocks dominated by the loop header").

Acceptance check: `contract()` text matches implementation; `testContractsDeclared` unchanged.

### F4 — MINOR — Branch-terminated split blocks are not pinned by any test
`src/ssa/opt.cpp:1959-1965` collects `split_targets` from both `Jump.target` and `Branch.true_target/false_target`; `tests/unit/ssa_opt_test.cpp:1232-1268` (`testInlineRetargetsSuccessorPhi`) only uses `jump`-terminated call blocks, and `testInliningClonesCall` (`:1318-1360`) calls from a `Return`-terminated block. Round-1 F4 is therefore only partially closed: if the Branch arm of `split_targets` regressed, the suite would stay green (`no-inline-phi-retarget` only kills via the Jump path).

Probe (passes on the current tree, so the code is right — the coverage is not): callee `pair(x) = {const 1; add x+1; return}`, caller branches to two call blocks that each `branch` to `{join, extra}`; both call sites inline, join phi edges are retargeted to the two continuations, IR verifies.

Correction: add that shape as `testInlineRetargetsSuccessorPhiBranch` and, if convenient, extend `no-inline-phi-retarget` to also drop the Branch retarget.

Acceptance check: new test fails when the `split_targets` Branch arm is removed; suite green otherwise.

---

### Verified / accepted (no finding)

- **Diff integrity:** `sha256sum reports/m10/M10.diff` = `3a60c4e6…659ef57`, matches `M10.diff.sha256`; applying it to `git archive 476198c` reproduces the working tree (gate outputs excluded) with no content differences.
- **Round-1 findings:** F1 fixed (retarget loop covers Jump *and* Branch, verified by probe); F2 fixed (`src/ssa/opt.cpp:1780` join-phi guard, `testAdceSkipsJoinWithPhi` pins it, mutant red); F3 fixed in code (branch gone); F5 fixed (`M10_IMPLEMENTATION.md:14-15` narrows O1 to size-level, `:84-87` explicitly disclaims runtime/binary wins).
- **Independent gate reproduction:** clean build; `langc_ssa_opt_tests` rc 0; `checks.tsv` 95 PASS / 0 FAIL (counted); `opt_differential.sh` "all workloads agree at O0/O1/O2" (status 132 SIGILL on the trap workloads is expected); all 11 mutants rebuild and abort the suite (`rc=134`), `mutations: 0 failure(s)` — none is a no-op, including `no-inline-phi-retarget` and `no-adce-join-phi-guard`.
- **Re-attack results:** strength reduction applies in range and refuses on endpoint-product overflow (`INT_MAX` factor, probe p5a/p5b); ADCE keeps diamonds whose arms call or whose values escape; SCCP edges only grow; inline recursion detection marks only true cycles; canonicalization's Branch-terminated preheader is covered by `testLoopAnalysisPreheader` (`tests/unit/ssa_opt_test.cpp:1037-1047`); `Unreachable`/`None` clone terminators do not index `block_map`.
- **Honesty & scope:** measurements (13/16, three workloads where inlining grows IR) match `opt_vs_baseline.tsv`; no runtime claim; changed set is exactly `src/ssa/opt.cpp`, `include/langc/ssa/opt.h`, `src/driver/main.cpp`, `tests/unit/ssa_opt_test.cpp`, `reports/m10/`, `research/DECISION_LOG.md` — no spec edits, no IR-surface change, no M11.

Skipped: I did not execute the emitted binaries under a simulator or re-run the 9-configuration ctest matrix (only gcc-debug); ASan/UBSan results rest on `checks.tsv`. Risk: F1 is IR-level only today (the frontend cannot emit loops), but it is a silent miscompile that no verifier catches, so it would become user-visible the moment loops are expressible.
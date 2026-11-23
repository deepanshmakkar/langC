MILESTONE: M10a
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 1  MINOR: 1
FINDINGS: C1 src/ssa/opt.cpp:1528-1556; M1 tests/unit/ssa_opt_test.cpp:1433-1466 (+ reports/m10/FIXES_CODE_ROUND_2.md:8, reports/m10/mutations.sh:52-58); m1 src/ssa/opt.cpp:2048-2056
EVIDENCE: reports/m10/{checks.tsv,test_counts.tsv,M10_IMPLEMENTATION.md,FIXES_CODE_ROUND_2.md,REVIEW_CODE_ROUND_2.md,mutations.sh,M10.diff,M10.diff.sha256}; independent probes/mutants described below

## Findings

**C1 — CRITICAL — src/ssa/opt.cpp:1528-1556 (endpoint test at :1549-1553), reached from src/ssa/opt.cpp:1606-1607.**
Spec: spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:289 (“No changed termination or overflow behavior”) and §8.
`compareRange` proves `iv <op> c` from the induction endpoints for **all** comparison operators, including `Equal` and `NotEqual`, which are not monotone. `at_low == at_high` is insufficient when `c` lies inside `[low, high]`.
Probe (synthetic, O2 + verifier): loop over `[0,9]`, body `%6 = Ne(iv,5)`; original interpreter returns 1, O2 replaces `%6` with `ConstBool(true)`, folds the branch, and returns 0. `%6 = Eq(iv,5)` folds to `false`, also returning 0. Both optimized programs pass `verify()`, so this is a silent miscompile.
Correction: `Eq` is constant true iff `low == high == c`, constant false iff `c < low || c > high`, otherwise unknown; `Ne` is the dual; keep the endpoint test only for `Less/LessEqual/Greater/GreaterEqual`.
Acceptance: add both-operator tests with an interior constant (including the `iv`-on-the-right form), assert the comparison survives or the interpreted result is unchanged; add a mutant that folds interior `Eq`/`Ne` and require the suite to go red; rerun the full gate.

**M1 — MAJOR — tests/unit/ssa_opt_test.cpp:1433-1466 (no test), reports/m10/FIXES_CODE_ROUND_2.md:8 (false claim), reports/m10/mutations.sh:52-58 (no mutant), guard src/ssa/opt.cpp:1925-1929.**
Spec: 03 §8 (each pass has tests and a stated preservation argument); 08:76-80 (isolated tests per pass).
The F2 guard itself is correct, but the claimed regression test `testInlineUnreachableCallee` does not exist anywhere in the test file (31 test functions; main lists all; no unreachable/spin/no-return case), and no mutant exercises the guard. Mutation deleting the guard block `src/ssa/opt.cpp:1925-1929` leaves the entire suite green (rc=0), so the critical F2 fix is unprotected.
Correction: add the may-trap self-loop callee with two call sites (asserting optimization succeeds, verification passes, and the call remains), plus a `no-unreachable-callee-guard` mutant.
Acceptance: guard-deletion mutant is red; baseline suite green; `spin` fixture retains the call and does not throw.

**m1 — MINOR — src/ssa/opt.cpp:2048-2056; reports/m10/M10_IMPLEMENTATION.md:60-62.**
`tail_wrapper` tests only callee shape, so a single-call-site wrapper-shaped callee whose call is *not* in tail position falls through to general inlining and is duplicated, contradicting the comment “a single call site only pays for inlining when the callee is a tail-position wrapper” and the documented budget.
Probe: caller `%1 = call wrap(p); %2 = 1; %3 = add %1,%2; ret %3` with one `wrap` block (const, neg, ret) optimized to `wrap call left=0, caller blocks=1→3`.
Correction: compute tail position at the call site (call last in block and caller terminator is `Return` with `value == call.dest`) or restrict the single-site allowance to the fast path; update the doc.
Acceptance: single non-tail site leaves the call (or doc explicitly permits the duplication), and the two inlining regression tests still pass.

## Verified independently
- `M10.diff.sha256` = `7363417c5aa55d024849132ac74085143bdf977d8705ad7d8e2a568d3098d43f`; regenerating the diff from `476198c` excluding gate outputs matches byte-for-byte. Changed set is exactly the five source/report areas listed; no spec edits, IR-surface change, or M11 work.
- Round-2 F1 fixed (`src/ssa/opt.cpp:1585-1587`); the `no-iv-header-guard` mutant is real: red at `tests/unit/ssa_opt_test.cpp:1264` with `header_compare_survived`. F3 contract text and F4 branch retarget are present; `no-branch-phi-retarget` and `no-jump-phi-retarget` both go red with `SSA phi has non-predecessor`, the right failure.
- ADCE arm/join phi guards, SCCP edge monotonicity, LICM cast-only hoisting, preheader phi retargeting, and strength-reduction overflow checks (int32 init/upper/step products plus the final checked add) held up under inspection and targeted probes.
- Evidence honesty: the three IR-growth workloads are recorded (`double_neg` 549→599, `dup_expr` 741→827, `inline_phi` 842→918), no runtime claim is made, and loop/inlining evidence is labelled IR-level only. `checks.tsv` is 95 PASS/0 FAIL; `test_counts.tsv` is 9 configurations × 20 tests.

Not checked: I did not rerun the full 95-check gate or every build configuration myself. Risk: C1 is verifier-clean and silent, so any O2 loop-body `==`/`!=` against an in-range constant can compute the wrong value until `compareRange` is fixed.
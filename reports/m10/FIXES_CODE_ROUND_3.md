# M10a round-3 findings and fixes

Source review: `reports/m10/REVIEW_CODE_ROUND_3.md` (NEEDS_CHANGES, 1 CRITICAL / 1 MAJOR / 1 MINOR).

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| C1 | CRITICAL | `compareRange` proved `iv == c` / `iv != c` from the endpoints only; for an interior constant the endpoints agree while the comparison is still undecided, so the loop body folded to a wrong constant | `Equal`/`NotEqual` are now decided exactly: true iff the range is a single value equal to `c`, false iff `c` lies outside `[low, high]`, undecided otherwise (`src/ssa/opt.cpp`, compareRange). The endpoint test remains for the ordered operators only | `testIvKeepsEqNeInteriorConstant` (loop over `[0, 10]`, `Eq(iv, 5)` and `Ne(iv, 5)` live); mutant `no-eq-ne-range` red |
| M1 | MAJOR | The F2 guard (`call.dest != kNoValue && returns.empty()`) was correct but untested: `testInlineUnreachableCallee` was claimed in `FIXES_CODE_ROUND_2.md` yet did not exist, and deleting the guard left the suite green | Added `testInlineUnreachableCallee` (may-trap self-loop callee, two call sites; the call stays and the program verifies) and mutant `no-unreachable-callee-guard` | mutant red; baseline suite green |
| m1 | MINOR | A single call site whose callee merely *looks* like a wrapper was duplicated by the general inline path, contradicting the documented budget | `inlineOneCall` takes `only_tail` (`sites[callee] < 2`) and returns before the general path, so a single site is only inlined through the in-place tail splice; comment and `M10_IMPLEMENTATION.md` aligned | `testSingleSiteNonTailNotInlined`; mutant `no-single-site-tail-requirement` red |

Verification: `langc_ssa_opt_tests` green; `reports/m10/mutations.sh` 16 mutants, 0 failures;
`reports/m10/opt_differential.sh` equal statuses at O0/O1/O2; full gate in `reports/m10/checks.tsv`.

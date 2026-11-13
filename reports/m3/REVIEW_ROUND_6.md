# M3 independent review — round 6

I'll start by inspecting the repository state and the authoritative documents.MILESTONE: M3
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 1
FINDINGS: M3R6-01 `src/sema/analyzer.cpp:424-425`
EVIDENCE: `reports/m3/M3.diff` (reverse-apply rc0, 84/84 post-images identical to working tree), independent CTest matrix gcc/clang Debug/Release/ASan/UBSan/ASan-UBSan 10/10 each, independent probe matrix (valid source, traps, names, types, nesting, 100k chains), HIR dumps, `reports/m3/checks.tsv`, `reports/m3/test_counts.tsv`

**M3R6-01 — MINOR — folded INT32_MIN HIR span uses the outermost unary, not the consumed negation**
- File:line: `src/sema/analyzer.cpp:424-425` (`frontend::Span{expression.span.byte_start, base->span.byte_end}`); test gap `tests/unit/sema_test.cpp:255-279` asserts only outer/middle Unary starts and the direct span.
- Spec ref: `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:13` (typed HIR retains source spans); round-5 M3R5-04 correction (`reports/m3/REVIEW_ROUND_5.md`): set the folded node’s span start to the consumed `Negate` token.
- Evidence (independent HIR dump): direct `-2147483648` Integer span 16..27 text `-2147483648` — fixed. Nested `-(-2147483648)`: folded Integer 16..29 text `-(-2147483648` (should start at inner `-` byte 18 → `-2147483648`), identical to its parent Unary span. Triple `- - -2147483648`: folded Integer 16..31 text `- - -2147483648` (should start at 20). Spaced `- -2147483648`: folded Integer 16..29 text `- -2147483648` (should start at 18). The child span includes enclosing unary text and excludes `)`; HIR source mapping is not tight/traceable.
- Correction: capture `const frontend::Span negation = chain.back()->span;` before `chain.pop_back()` and build the folded node with `{negation.byte_start, base->span.byte_end}`; add HIR span assertions for nested/spaced/triple folded Integer nodes in `tests/unit/sema_test.cpp`.
- Acceptance: HIR dump/unit assertions show direct span text `-2147483648` (16..27), nested and spaced folded Integer text `-2147483648` starting 18, triple folded Integer text `-2147483648` starting 20, while outer/middle Unary starts remain 16/18; evaluation still traps `unary negation`; all 10 CTest targets green in Debug/Release/ASan/UBSan/ASan-UBSan; diff regenerated and post-images match.

Prior round-5 findings rechecked and genuinely fixed: M3R5-01 (nested-block recursion 0,4,10,16,27,32,62,63,64,100,200,256,511 → deterministic `call depth limit exceeded`, no SIGSEGV, all six configs); M3R5-02 (512 tail blocks = 1, 512 non-tail block-init chain = 1, 511 nested ifs x=0/x=1, 200/500/510 right-deep, 100k left/unary chains); M3R5-03 (all 39 reserved function/param/local names rc1 E0101, ordinary names accepted); M3R5-04 direct span fixed, but nested/spaced folded-node span remains wrong → M3R6-01.

Other independent checks: parser 512 accepted, 513/2000 blocks and 513 ifs → E0103, no crash; JSON 100 records sorted, E0705 last; human cap 100; W0001 and underscore exemption; unit-locals message; M2 contract/golden/fuzz regressions pass; Release assertions active. Crafted ill-formed HIR (null condition `src/sema/evaluator.cpp:358`, null call arg `:327`, OOB let slot `:134`, 100k block chain destructor) crashes or aborts, but no source path reaches it — analyzer/driver gating holds — so it is reported as an out-of-contract note, not a gate finding.

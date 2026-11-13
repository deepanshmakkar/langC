# M3 independent review — round 5

I'll start by orienting in the repository and reading the authoritative documents.MILESTONE: M3
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 2  MINOR: 1
FINDINGS: M3R5-01 `src/sema/evaluator.cpp:339-342` (also `:311-312`, `:115-116`, `:164-165`); M3R5-02 `src/sema/evaluator.cpp:115-116`, `:164-165`; M3R5-03 `src/frontend/parser.cpp:361-369`, `:423-424`, `:581-582`; M3R5-04 `src/sema/analyzer.cpp:423-427`
EVIDENCE: `reports/m3/checks.tsv` (53/53 PASS), `reports/m3/test_counts.tsv` (9 configs × 10/10), `reports/m3/M3.diff` (reverse-apply OK; sha256 `6741706a28e6bc8fc15d7c37862564db76ea8ce7b6ee32a833409afa054dc8f0`), independent fresh Debug/Release/ASan-UBSan builds, `tests/unit/sema_test.cpp:145-162`, `reports/m3/REVIEW_ROUND_4.md`, `reports/m3/FIXES_ROUND_4.md`

## Findings

### M3R5-01 — CRITICAL — unresolved round-4 evaluator stack overflow
- **file:line:** `src/sema/evaluator.cpp:339-342` resets `depth_ = 0` for every source call; `:311-312` allows 1024 calls; `:115-116`/`:164-165` guard only the current call's C++ recursion. Regression test: `tests/unit/sema_test.cpp:145-162`.
- **Spec:** SCOPE.md M3 gate (evaluator traps must be deterministic; no crashes); `01_LANGUAGE_SPEC.md` §17 reference evaluator; round-4 acceptance in `reports/m3/REVIEW_ROUND_4.md`.
- **Evidence:** independent fresh builds, valid `fn f() -> i32 {` + n nested blocks + `f()` + `}`:
  - Debug: SIGSEGV rc139 for **n=10–63**; n≥64 traps “evaluation depth limit exceeded”.
  - Release: SIGSEGV rc139 for **n=27–63**; n≥64 traps.
  - ASan/UBSan: ASan stack-overflow rc1 for **n=4–63**; n≥64 traps.
  - n=0 reaches the 1024-call-depth trap, so ordinary recursion is still bounded.
  The added n=64 test passes for the wrong reason: the 64th nested block trips `kMaxEvalDepth` *before* `f()` is called, so it never exercises nested-block recursion. The test also only checks for the substring `"depth"`.
- **Correction:** do not rely on per-call recursion with a reset depth. Use an explicit evaluator frame stack/trampoline, or a global C++ frame budget that includes call frames and traps deterministically before stack exhaustion. Do not merely raise `kMaxEvalDepth`.
- **Acceptance:** n=0 still traps at call depth 1024; n=4,10,16,27,32,62,63,64 all terminate with an `EvalResult` trap, never SIGSEGV/ASan stack-overflow, in Debug/Release/ASan/UBSan; full CTest remains green.

### M3R5-02 — MAJOR — depth guard falsely traps valid non-recursive expressions
- **file:line:** `src/sema/evaluator.cpp:115-116`, `:164-165`; each nested block charges both `evalExpr` and `evalBlock`, so the effective limit is only 63 block expressions.
- **Spec:** SCOPE.md M3 gate (evaluator results match hand calculations); `01_LANGUAGE_SPEC.md` §17; parser nesting cap 512 in `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:151`.
- **Evidence:** `fn f() -> i32 {` + n×`{` + `1` + n×`}` + `}` parses and analyzes clean. n=0,1,62,63 evaluate to `1`; **n=64,100,127,128,500** trap “evaluation depth limit exceeded”. A valid expression with 64 nested blocks is rejected even though there is no call/stack risk.
- **Correction:** distinguish expression/block nesting from source-call recursion. Evaluate block chains iteratively, or size/limit the budget so parser-accepted non-call nesting is not falsely rejected.
- **Acceptance:** n=64,100,512 nested literal blocks evaluate to `1`; recursive n=0 still reaches the call-depth trap; n=64 around recursion remains a deterministic trap with no signal.

### M3R5-03 — MAJOR — reserved type/trait names accepted as declarations
- **file:line:** `src/frontend/parser.cpp:361-369` (`parseFunction`), `:423-424` (`parseParameter`), `:581-582` (`parseLet`); names are accepted as ordinary `TokenKind::Identifier` and indexed by `src/sema/analyzer.cpp:165-182`.
- **Spec:** `01_LANGUAGE_SPEC.md:31`: `Self`, `unit`, `never`, `bool`, `i8`…`str` are reserved type names and `Copy`, `Drop`, `Fn`, `FnMut`, `FnOnce` are reserved trait names; they “cannot be declared as user identifiers or module components.”
- **Evidence:** independent `langc check` accepts with rc0 and zero diagnostics:
  - `fn i32() -> i32`, `fn bool()`, `fn unit()`, `fn never()`, `fn Copy()`, `fn Fn()`
  - parameter named `i32` in `fn f(i32: i32) -> i32 { i32 }`
  - locals named `bool`, `unit`, `never`
- **Correction:** reject reserved type/trait names at function/parameter/local declaration sites, or in name resolution before adding them to the symbol table; emit one deterministic diagnostic.
- **Acceptance:** all cases above are rejected with a diagnostic; ordinary identifiers and existing positive M2/M3 tests remain accepted.

### M3R5-04 — MINOR — direct minimum-literal HIR span omits the unary minus
- **file:line:** `src/sema/analyzer.cpp:423-427` creates the folded `Integer` node with `base->span`; `tests/unit/sema_test.cpp:272-274` checks only the node kind.
- **Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:13` (HIR carries resolved types and source spans); `01_LANGUAGE_SPEC.md` §10.1 direct minimum-literal folding.
- **Evidence:** `fn a() -> i32 { -2147483648 }` produces HIR `Integer`, type `i32`, value `INT_MIN`, span `17..27` = text `2147483648`; the `-` at byte 16 is excluded. The nested case has correct outer/operand spans; only the direct folded node is inconsistent.
- **Correction:** when folding the directly applied `-`, set the resulting node’s span start to the consumed `Negate` token (or retain a `Unary` node); assert the span text in the unit test.
- **Acceptance:** direct HIR span text is `-2147483648`; nested min spans and diagnostics are unchanged.

## Rechecked without additional findings
- **Unit-type messages:** pass. Let annotation reports “unit locals”, not “unit parameters”; parameter position still reports “unit parameters”; contract checks pass.
- **Nested minimum-literal HIR:** nested `-(-2147483648)`, spaced, suffixed, and parenthesized forms analyze/evaluate correctly; outer HIR spans pass. Only the direct span issue above remains.
- **Ordinary call-depth trap:** n=0 recursion reaches “call depth limit exceeded” in all tested configs.
- **Prior findings:** unit locals, non-unit call statements, `E0002` literal range, shadowed callee, function-item use, `W0001`, 100k left-deep chain, and binary error span are genuinely fixed.
- **M2 regressions / Release assertions:** full matrix 53/53 and 9 configs × 10/10; Release sema test compiles with `-DNDEBUG -UNDEBUG`, so assertions are active.
- **HIR safety in the CLI:** parse-valid ill-typed/unsupported programs produced no HIR (`hir=0`); frontend errors gate sema in `src/driver/main.cpp`. Direct `analyze()` can still build HIR from a parser-error AST if a caller ignores frontend diagnostics; the driver does not.
- **Evidence accuracy:** the reported 53/53 and 9×10/10 are reproducible, but they do not cover the crashing 4–63 nested-block range; the round-4 claim that the nested-block case is fixed is not supported.

Skipped a second full 9-config rerun after the probes; crash thresholds vary with compiler/stack layout, but the defect is configuration-independent.

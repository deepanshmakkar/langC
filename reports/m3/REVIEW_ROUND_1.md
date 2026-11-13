I'll start by inspecting the repository state, the diff, and the authoritative documents.MILESTONE: M3
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 5  MINOR: 4
FINDINGS: M3-01 `src/sema/analyzer.cpp:270-295`; M3-02 `src/sema/analyzer.cpp:310-318`; M3-03 `src/sema/analyzer.cpp:354-368` (emit at 361); M3-04 `src/sema/analyzer.cpp:489-531` (lookup at 502-503); M3-05 `src/sema/evaluator.cpp:143-174,190-245`; M3-06 `tests/unit/sema_test.cpp:133-140`; M3-07 `src/sema/analyzer.cpp:208-234,270-295` (no W0001); M3-08 `src/sema/analyzer.cpp:370-381`; M3-09 `CMakeLists.txt:162-166`, `build/release/build.ninja:588-590`, `tests/unit/sema_test.cpp`, `reports/m3/REVIEW_REQUEST.md`
EVIDENCE: `reports/m3/M3.diff` (reverse-apply OK; base+diff equals working tree); fresh Debug/g++ Ninja build and CTest 10/10; CLI/evaluator probes; `reports/m3/checks.tsv`, `reports/m3/test_counts.tsv`, `reports/m3/logs/`, `reports/m3/run_checks.out`. Full 9-configuration matrix was not rerun because the repository is mounted read-only and the writable sandbox is ephemeral; Debug CTest and contracts were independently rerun, and the other configuration logs were inspected.

## Verification performed

- `git apply --check -R reports/m3/M3.diff` succeeds. Applying `M3.diff` to a clean `3a71f95` archive produced a tree identical to the working tree apart from ignored `*.__old`/report artifacts; post-images match.
- Fresh copy of the working tree, Debug + GCC + Ninja build succeeded; `ctest` passed 10/10, including `langc_sema_tests` and `langc_sema_contract`.
- No M2 regression found: M2 frontend/golden CTest tests pass; the M2 fixture arity change is a legitimate correction.
- No M4+ implementation found: sema is only wired into `langc check`; `build`/`run` still return 2 with the M4 message.
- Direct evaluator probes confirmed checked add/sub/mul overflow, division/remainder by zero, `MIN / -1`, `MIN % -1`, runtime unary-MIN, dividend-sign remainder, bool equality, if/return propagation, and the call-depth implementation (`recurse` traps “call depth limit exceeded”).
- Unsupported constructs tested (`while`, `var`, `match`, `use`, casts, wildcard bindings, unit parameters, non-call expression statements) are rejected with E0701.

## Findings

### M3-01 — MAJOR — Unit-typed locals are accepted

- Location: `src/sema/analyzer.cpp:270-295`; after the local type is established at 281-287 there is no check that it is `i32` or `bool`.
- Spec: `SCOPE.md:59-62` (“Local inference is limited to these types”; “`unit` … is not a parameter or local-binding type”); `SCOPE.md:172`; `SCOPE.md:201`; M3 gate `SCOPE.md:335-340`.
- Evidence: fresh-build `langc check` returns 0 for `fn main() -> i32 { let x = (); 0 }` and for `fn main() -> i32 { let x = f(); 0 }` with `fn f() -> unit {}`. The evaluator also accepts both.
- Correction: after inferring/annotating a local, require `I32` or `Bool`; otherwise emit E0701 (“valid v2.1 feature excluded by this MVP”) and do not insert the binding or emit valid HIR.
- Acceptance: both programs above return 1 with E0701 and no HIR; valid `i32`/`bool` locals remain accepted; add positive/negative contract tests.

### M3-02 — MAJOR — Non-unit call statements are accepted

- Location: `src/sema/analyzer.cpp:310-318`; `analyzeStatementExpression` analyzes any expression and never checks that it is a direct call returning `unit`.
- Spec: `SCOPE.md:86-87` (“An expression statement is restricted to a direct call whose result type is `unit`”); M3 gate `SCOPE.md:335-340`.
- Evidence: fresh-build `fn f() -> i32 { 7 } fn main() -> i32 { f(); 0 }` returns 0 and the evaluator runs it. The parser already rejects non-call statements (`1;`, `x;` → E0701), so calls are the remaining hole.
- Correction: require an ExprStmt to be a direct `Call` whose type is `Unit`; otherwise emit E0701 and do not lower it.
- Acceptance: the program above returns 1 with E0701; `fn f() -> unit {}` used as `f();` remains accepted; add a test for both.

### M3-03 — MAJOR — Out-of-range literals emit E0303 instead of E0002

- Location: `src/sema/analyzer.cpp:354-368`, specifically the `add("E0303", ...)` at line 361.
- Spec: `SCOPE.md:150` requires E0002 for “Invalid numeric literal, suffix or range”; `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:122,133` assigns E0002 to literal/suffix/range and E0303 to cast/numeric-operation typing, with stable-code semantics.
- Evidence: `fn main() -> i32 { 2147483648 }` and `0x80000000` both produce `error[E0303]: integer literal is out of range for 'i32'`; `1i64` is also reported as E0303. The contract tests only grep codes for other cases, so this escaped.
- Correction: emit E0002 for all literal parse/suffix/range failures; reserve E0303 for its assigned meaning.
- Acceptance: contract tests assert E0002 (and not E0303) for `2147483648`, `0x80000000`, and `1i64`; directly-negated `-2147483648` remains accepted.

### M3-04 — MAJOR — Call resolution ignores local/parameter shadowing

- Location: `src/sema/analyzer.cpp:489-531`; the callee is looked up only in `function_index_` at 502-503, never through the lexical scopes.
- Spec: `01_LANGUAGE_SPEC.md:488` — unqualified resolution order is innermost local/parameter scope, then current-module declarations, then imports; a local/parameter may shadow an imported item. `SCOPE.md:64-65` requires v2.1 name resolution.
- Evidence: `fn f() -> i32 { 7 } fn main() -> i32 { let f: i32 = 1; f() }` returns 0 and evaluates to 7, silently calling the module function. The same code path applies to a parameter named `f`.
- Correction: resolve the callee through the scopes first. If a local/parameter is found, reject the call (E0301 “called value is not a function”, or E0701 if treated as an excluded function-value feature); never fall back to a same-named module function.
- Acceptance: local-shadow and parameter-shadow calls return 1 with a diagnostic; unshadowed calls still resolve; add tests.

### M3-05 — MAJOR — Evaluator stack overflow on deep left-deep expressions

- Location: `src/sema/evaluator.cpp:143-174` (`evalExpr`) and `190-245` (`evalBinary`); recursion depth equals AST/binary-chain length. `kMaxEvalSteps` at line 14 and the per-statement/expression `step()` checks at line 98 do not bound C++ recursion.
- Spec: `01_LANGUAGE_SPEC.md:524-528` (tree-walking evaluator is a correctness oracle; unsupported operations must be rejected, not approximated); M3 evaluator gate `SCOPE.md:335-340`.
- Evidence: `langc check` accepts a generated `fn main() -> i32 { 1+1+… }` with 20,000 terms (rc 0; flat chain is not parser-nesting-limited). Evaluating the same HIR via the public evaluator API crashes with SIGSEGV/rc 139 at 20,000 and 100,000 terms; 5,000 terms returns 5001. The crash occurs inside `evaluate()` before a result/dump.
- Correction: add an explicit evaluator recursion-depth guard that returns a trap (e.g. “evaluation depth limit exceeded”), or evaluate binary chains iteratively; ensure the trap propagates through `run()`.
- Acceptance: 20,000/100,000-term chains return `EvalResult{ok=false, trap=...}` rather than crashing; add a regression test and run it under ASan/UBSan.

### M3-06 — MINOR — Call-depth unit test is vacuous

- Location: `tests/unit/sema_test.cpp:133-140`.
- Spec: M3 gate requires evaluator traps to be demonstrated; `01_LANGUAGE_SPEC.md` keyword rules.
- Evidence: the test uses `fn loop() -> unit { loop(); }`, but `loop` is a reserved keyword (`src/frontend/lexer.cpp:115`, `src/frontend/token.cpp:68`). The parser emits E0101 “expected a function name” and drops the function. The test ignores frontend diagnostics; `sema.hasErrors()` is false because no sema error exists; `evaluate("loop")` returns the unrelated trap “unknown function `loop`”, so all assertions pass without exercising depth. A proper `fn recurse() -> unit { recurse(); }` probe does trap with “call depth limit exceeded”.
- Correction: rename the function to `recurse`; assert the frontend produced no diagnostics; assert the trap contains the call-depth message.
- Acceptance: the test fails if the call-depth check is removed, and passes with the current implementation.

### M3-07 — MINOR — W0001 unused local/parameter warning is not implemented

- Location: `src/sema/analyzer.cpp:208-234,270-295`; no warning is emitted anywhere. `add()` only creates errors.
- Spec: `SCOPE.md:164` and `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:161` require W0001 for unused locals/parameters, with underscore-prefixed names exempt.
- Evidence: `fn main() -> i32 { let unused = 1; 0 }` returns 0 with no diagnostic; an unused parameter behaves the same.
- Correction: track reads of parameters and locals, emit W0001 (warning severity, not an error) after each function body; exempt names beginning with `_`; ensure warnings do not set `hasErrors`.
- Acceptance: unused local/parameter emits W0001 in human and JSON output with rc 0; `_x` emits nothing; used bindings emit nothing; add tests.

### M3-08 — MINOR — Function-item use is misreported as an unresolved name

- Location: `src/sema/analyzer.cpp:370-381` (`analyzeName` searches only locals).
- Spec: `01_LANGUAGE_SPEC.md:488` resolution order includes current-module declarations; `SCOPE.md:155,158` distinguish unresolved names (E0201) from valid v2.1 features excluded by the MVP (E0701).
- Evidence: `fn f() -> i32 { 1 } fn main() -> i32 { f }` and `let g = f;` both report `error[E0201]: unknown name 'f'`, although `f` is declared.
- Correction: resolve declared functions in expression-name position; if function-item values are excluded from the MVP, emit E0701 (“function values are unsupported in this MVP”) rather than E0201. Keep E0201 for genuinely undeclared names.
- Acceptance: non-call use of a declared function returns 1 with E0701; `missing` still returns E0201; add tests.

### M3-09 — MINOR — Test evidence overstates coverage

- Location: `reports/m3/REVIEW_REQUEST.md` claims “1,000,000-step limits” are tested; no step-limit test exists in `tests/unit/sema_test.cpp` or `tests/m3/semantic_contract_test.sh`. `CMakeLists.txt:162-166` builds `langc_sema_tests` from assert-based code, while `build/release/build.ninja:588-590` compiles it with `-O3 -DNDEBUG`; all `assert`s are removed in the Release configurations, so `test_counts.tsv`’s Release “10/10” is a no-op test pass.
- Spec: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` M3 gate/evidence requirements; the claimed step limit is part of the M3 evidence.
- Evidence: no test references `1000000`/step limit; Release compile flags confirmed; the test binary only prints “sema tests passed” and returns 0 in Release.
- Correction: either add a step-limit test and a real assertion harness, or remove the claim; compile test targets with assertions enabled in Release (e.g. `-UNDEBUG`) or use explicit checks instead of `assert`.
- Acceptance: a step-limit test traps as expected; a Release CTest test fails when an assertion is deliberately false; evidence counts distinguish smoke tests from assertion tests.

## Gate assessment

The diff is structurally clean, M2 is not regressed, and the core arithmetic/trap behavior is mostly correct. However, M3’s gate is not met: ill-typed/unsupported constructs reach HIR (M3-01, M3-02), name resolution is incomplete (M3-04, M3-08), the evaluator crashes instead of trapping on a valid deeply nested expression (M3-05), and a required diagnostic code is wrong (M3-03). These are ordinary in-scope defects, so the verdict is `NEEDS_CHANGES`, not `OWNER_BLOCKER`.
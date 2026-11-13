MILESTONE: M2
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 1  MINOR: 3
FINDINGS: C1 `include/langc/frontend/ast.h:36-81`; M1 `src/frontend/lexer.cpp:761-762`; m1 `src/frontend/lexer.cpp:552-577`; m2 `src/frontend/parser.cpp:963-968`; m3 `src/frontend/parser.cpp:573-579,698-733,559`
EVIDENCE: `reports/m2/M2.diff`; `reports/m2/checks.tsv`; `reports/m2/test_counts.tsv`; `reports/m2/run_checks.out`; `reports/m2/logs/`; `tests/m2/frontend_contract_test.sh`; `tests/m2/golden_test.sh`; `tests/fuzz/frontend_fuzz_smoke.cpp`

### Findings

**C1 — CRITICAL — recursive AST destruction crashes on long valid expressions**
- File:line: `include/langc/frontend/ast.h:36-81` (recursive `unique_ptr` members and implicit destructor); construction sites `src/frontend/parser.cpp:735-758`, `:698-712`.
- Spec: `SCOPE.md:328-330` requires malformed input to produce bounded diagnostics rather than crashes or unbounded recursion. A 100,000-operator expression is valid source within the 16 MiB/1,000,000-token limits.
- Evidence: `build/debug/langc check` on `fn f() -> i32 { return ` + 100000 `-` + `1; }` exits 139; 100,000 additive operators also exit 139. `build/asan/langc` reports `AddressSanitizer: stack-overflow` with repeated `langc::frontend::Expr::~Expr() ... ast.h:36:8`. The 2,000-input, max-length-256 fuzz smoke test cannot reach this depth.
- Correction: make AST teardown iterative (explicit worklist, arena, or non-recursive destructor), or enforce an expression-depth bound that emits a bounded diagnostic before destruction. Add long unary/binary-chain regression and fuzz cases.
- Acceptance: 100k-unary and 100k-additive files complete under Debug/ASan/UBSan with no stack overflow and either rc0 with valid AST or a bounded diagnostic such as E0103; no ASan crash.

**M1 — MAJOR — invalid non-ASCII code scalars are diagnosed byte-by-byte with wrong spans/columns**
- File:line: `src/frontend/lexer.cpp:761-762`; `SourceFile::position` already counts Unicode scalars at `src/frontend/source.cpp:102-141`.
- Spec: `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:92-94` (Unicode-scalar columns, byte-offset spans), `:194` (UTF-8 byte offsets), `:149` (E0001).
- Evidence: valid UTF-8 `fn main() -> i32 {\n\treturn é;\n}` produces two E0001 records for one scalar, at 2:12 and 2:13. JSON spans are `27..28` and `28..29`; the second is zero-width. The human output draws overlapping carets. The fallback uses `position_ + 1` and advances one byte, so continuation bytes become separate characters.
- Correction: decode the scalar length at the invalid character (`utf8ScalarLength`, already defined at `lexer.cpp:19`), emit one E0001 with span `position_ .. position_ + length`, and advance the full scalar. Add Unicode-outside-comments/string tests for human and JSON output.
- Acceptance: the file above reports exactly one E0001 for `é`, with `byte_start=27`, `byte_end=29`, start column 12, end column 13, and one caret; JSON remains valid.

**m1 — MINOR — empty character literal reports “unterminated” instead of invalid scalar**
- File:line: `src/frontend/lexer.cpp:552-577`.
- Spec: `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:123-125`; `SCOPE.md:152-153`. E0102 is “Unterminated block/comment/string”; E0003 is “Invalid string/character escape or Unicode scalar”.
- Evidence: `fn f() -> i32 { return ''; }` outputs `E0102: unterminated character literal` at 1:24 with a two-character caret. The literal is terminated; it contains zero scalars.
- Correction: after the opening quote, if the next byte is `'`, emit E0003 (“character literal must contain one scalar”) and consume the closing quote.
- Acceptance: the same input reports E0003, not E0102, with one diagnostic; add it to unit/negative golden tests.

**m2 — MINOR — `else if` is accepted but is outside the stated MVP form and untested**
- File:line: `src/frontend/parser.cpp:963-968`.
- Spec: `SCOPE.md:78-80` defines the MVP form as `if condition { ... } else { ... }`; `SCOPE.md:141-143` requires valid v2.1 features excluded from the MVP never to be silently accepted. `01_LANGUAGE_SPEC.md:275` confirms `else if` is valid v2.1.
- Evidence: `fn f() -> i32 { return if true { 1 } else if false { 2 } else { 3 }; }` returns rc0 with empty stderr. No positive/negative test or README statement defines this as accepted.
- Correction: either reject `else if` with E0701 under the MVP boundary, or explicitly document it as part of the accepted subset and add a golden/contract test. Do not leave it silently accepted.
- Acceptance: the construct either returns rc1 with E0701 in a negative test, or rc0 in a documented positive test; no untested acceptance.

**m3 — MINOR — excluded valid v2.1 forms use generic E0101 instead of E0701**
- File:line: `src/frontend/parser.cpp:573-579` (`let mut`), `:698-733` (no logical/shift handling), `:559` (generic expected-`;`/`}` error).
- Spec: `SCOPE.md:141-143` and `:158` require E0701 for valid v2.1 features excluded by the MVP; `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:154` defines E0701.
- Evidence: `let mut x = 1;` reports E0101 “expected a binding name”; `true && false` and `1 << 2` report E0101 “expected `;` or `}`” at the operator. They are rejected, not accepted, but the required diagnostic class is E0701.
- Correction: add explicit unsupported-feature branches for `mut` after `let`, and for `&&`, `||`, `<<`, `>>` (and audit other excluded operators) to emit E0701.
- Acceptance: negative tests for these forms assert rc1 and E0701; no silent acceptance or generic syntax-error substitution.

### Gate assessment

The reported matrix is present: 49/49 checks PASS, 9 configurations × 8/8 tests, and `ctest-gcc-debug` 8/8. I independently reproduced representative valid/invalid/JSON/limit behavior and found no M2+ semantic or codegen implementation. However, C1 and M1 are real frontend defects that the 49-check suite does not cover, and C1 directly fails the M2 “no crashes/unbounded recursion” gate. The verdict is therefore `NEEDS_CHANGES`, not `PASS`. No repository files were modified.
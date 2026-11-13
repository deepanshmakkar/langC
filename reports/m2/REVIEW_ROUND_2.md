MILESTONE: M2
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 2  MINOR: 3
FINDINGS: M2-R2-01 `src/frontend/lexer.cpp:570-582`; M2-R2-02 `src/frontend/parser.cpp:495-496,639-640,973-974,566`; M2-R2-03 `src/frontend/diagnostic.cpp:120-130`; M2-R2-04 `src/frontend/parser.cpp:815-818,559,964-965`; M2-R2-05 `src/frontend/lexer.cpp:446-447`
EVIDENCE: `/home/debianuser/projects/compiler/reports/m2/M2.diff`, `/home/debianuser/projects/compiler/reports/m2/REVIEW_ROUND_1.md`, `/home/debianuser/projects/compiler/reports/m2/FIXES_ROUND_1.md`, `/home/debianuser/projects/compiler/reports/m2/checks.tsv`, `/home/debianuser/projects/compiler/reports/m2/test_counts.tsv`, `/home/debianuser/projects/compiler/reports/m2/logs/`; independent reruns from `/dev/shm` (no repository writes)

## Independent verification

`git apply --check -R reports/m2/M2.diff` returned 0, so the diff post-images match the working tree. Reviewed the actual frontend/parser/AST/driver/tests and the normative spec sections. Ran independent fixtures under `/dev/shm`; no repository files were created or modified.

Prior finding closure:

| Prior | Status | Evidence |
|---|---|---|
| C1 recursive AST destruction | **CLOSED** | 100k unary and 100k additive expressions: rc 0, stderr empty under debug, release, ASan, UBSan, ASan+UBSan. |
| M1 one UTF-8 scalar byte-by-byte | **CLOSED** | `return é;` produced exactly one `E0001`, JSON span byte 27..29, line 2 column 12..13. |
| m1 empty char `E0102` | **CLOSED for empty** | `''` now one `E0003`; multi-character forms remain broken (M2-R2-01). |
| m2 else-if silently accepted | **CLOSED** | `else if` now emits `E0701`; recovery also emits a spurious `E0101` (M2-R2-04). |
| m3 excluded operators/`let mut` | **CLOSED** | `let mut`, logical/bitwise and shift forms emit `E0701` only in the tested cases. |

Contract 49/49 passed; golden and fuzz tests passed under debug/ASan/UBSan. All build trees were up to date (`ninja -n`: no work). `check` is frontend-only and `build`/`run` return 2 with the M4 message. M1 version/help behavior is preserved.

## Findings

### M2-R2-01 — MAJOR: multi-character character literals become lifetimes/wrong diagnostics

`src/frontend/lexer.cpp:570-582` only treats a quoted form as a character-literal error when the next scalar is an identifier start. Observed:

- `'a b'` → lexer emits a `Lifetime` token `'a` at line 579, then a single `E0102: unterminated character literal` at the trailing quote. The spec explicitly says a quoted multi-character form is a lexical error, **not** a lifetime token.
- `'12'` → two `E0102` diagnostics, not `E0003`.
- `'éa'` → two `E0102` diagnostics.
- `'ab'` → `E0003`, so behavior is inconsistent even among multi-scalar forms.
- `''` → `E0003` only.

Spec: `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:49-50`; `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:123,125`.

Correction: after the apostrophe, scan the complete quoted candidate through its closing quote/newline. If a closing quote exists and the content is not exactly one scalar or one valid escape, consume through the closing quote and emit one `E0003` spanning that literal. Emit `Lifetime` only for apostrophe + identifier with no closing quote. Keep empty `''` as `E0003`.

Acceptance: `'a b'`, `'12'`, `'éa'`, `'ab'`, `''` each produce exactly one `E0003` and no `Lifetime`/`E0102`; `'a'` is a char token; `'a` is a lifetime. Add unit and contract cases.

### M2-R2-02 — MAJOR: effective nesting limit is about 256 blocks, and E0103 cascades

`src/frontend/parser.cpp:495-496`, `:639-640`, and `:973-974` each call `enterNesting`; a block therefore consumes two levels and an `if` consumes three. Observed:

- 256 nested blocks: rc 0.
- 257 nested blocks: rc 1, 100 records: `E0103` plus 98 spurious `E0101` plus `E0705`.
- 600 nested braces: same 98-`E0101` cascade.
- 510 nested parentheses: rc 0; 511+: rejected.
- 170 nested `if`s: rc 0; 200: rejected.

`src/frontend/parser.cpp:566` emits “expected `}`” at every unwinding frame after `aborted_`, producing the cascade. The spec says the parser is capped at 512 syntactic nesting levels and reaching the cap produces `E0103`, not stack overflow: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:151`; `SCOPE.md:126`. The implementation counts parser frames, so valid inputs below 512 block levels (for example 257 nested blocks) are rejected.

Correction: count user-visible syntactic nesting once per construct (block/if/grouping/call), not once in both `parseExpression` and `parseBlock`; preserve stack safety. Once `aborted_` is set by `E0103`, suppress the subsequent `E0101` diagnostics and unwind without reporting missing delimiters.

Acceptance: 512 nested blocks are accepted; 513 emits `E0103`; 600 braces emit `E0103` with no `E0101` cascade; 100k unary/additive remain rc 0 under ASan/UBSan. Add a positive 512-level boundary test, which the current contract lacks.

### M2-R2-03 — MINOR: exact-100 diagnostic cap loses the 100th diagnostic

`src/frontend/diagnostic.cpp:120-130` keeps only 99 ordinary diagnostics and replaces the 100th with `E0705`. Observed:

- 99 generated `E0001`s → 99 ordinary records.
- 100 → 99 ordinary + `E0705`.
- 101/150 → 99 ordinary + `E0705`.

Spec 08 says the 99+`E0705` form applies when **further** diagnostics would exceed the cap: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:154`. At exactly 100, the 100th record fits and should be ordinary.

Correction: retain 100 ordinary records; when the 101st is attempted, replace the 100th with `E0705`. Acceptance: 100 diagnostics → 100 ordinary, no `E0705`; 101 → 99 ordinary + final `E0705`; 99 → 99 ordinary. Pin this boundary in the unit/contract tests.

### M2-R2-04 — MINOR: excluded valid v2.1 features use `E0101` instead of `E0701`

Observed:

- `[1, 2]` → `E0101` at `[` plus `E0701: index expressions`.
- `p { x: 1 }` → `E0101` only.
- `a::b` → `E0101` only.
- `else if` → `E0701` plus an extra `E0101` at the outer `else`.

Relevant code: `src/frontend/parser.cpp:815-818` treats `[` after an expression as an index; `:559` reports `E0101` for the struct-literal form; `:964-965` is the generic `E0101` primary fallback. `E0701` is the normative “Unsupported language feature” code: `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:154`; the M2 gate requires excluded features not to be silently accepted, and the round-1 m3 fix established `E0701` for excluded operators: `SCOPE.md:321-326`.

Correction: recognize array literals at primary start, `Name { ... }` struct literals, path/`::` expressions, and else-if as unsupported constructs; emit exactly one `E0701` and skip the balanced construct, without the misleading `E0101`. Add assertions that the code set contains `E0701` and no extra `E0101`.

### M2-R2-05 — MINOR: string literals accept the invalid escape `\'`

`src/frontend/lexer.cpp:446-447` accepts both `\'` and `\"` for every literal. Observed: `"\'"` is accepted and reaches the parser as an (unsupported) string literal, producing only `E0701`; `"\q"` correctly produces `E0003`. The string escape list is `\\`, `\"`, `\n`, `\r`, `\t`, `\0`, `\u{HEX}`; `\'` is not a valid string escape: `01_LANGUAGE_SPEC.md:51`; `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:123`.

Correction: make `consumeEscape` context-aware. Strings accept the string escape set; character literals accept the character set from line 49. Invalid escapes must emit `E0003` and prevent a literal token from being accepted. Acceptance: `"\'"` → exactly one `E0003`, no parser `E0701`; `"\\"`, `"\""` remain valid; `'\''` remains valid.

## Remaining observations

- The 100k unary/additive stress is genuinely closed, including release and both sanitizer variants.
- The non-ASCII scalar span is genuinely closed.
- The contract’s grep-based `E0701` checks are too weak: they pass despite the extra `E0101` in else-if and the array case, and they do not cover the empty/100-diagnostic or 512-nesting boundaries.
- No `OWNER_BLOCKER`: these are ordinary in-scope frontend defects, not scope or owner decisions.
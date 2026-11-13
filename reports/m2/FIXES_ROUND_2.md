# M2 Round 2 — Implementer Fixes

Review verdict: `NEEDS_CHANGES` — 0 critical, 2 major, 3 minor.
Full review: `reports/m2/REVIEW_ROUND_2.md`.

## M2-R2-01 — Multi-character char literals (MAJOR)

Problem: `'a b'`, `'12'`, `'éa'`, `'ab'`, `''` produced lifetimes or
wrong `E0102`/`E0003` sequences instead of one lexical `E0003`.

Fix: `src/frontend/lexer.cpp` now scans a complete quoted candidate through its
closing quote. If the closing quote exists and the content is not exactly one
Unicode scalar or one valid escape, it consumes the whole literal and emits one
`E0003`. A lifetime is only apostrophe + identifier with no closing quote.

Evidence:
- `tests/unit/frontend_test.cpp::testCharLiteralLexing` covers `'a'` (Char),
  `'a` (Lifetime), and all five malformed multi-character forms.
- `tests/m2/frontend_contract_test.sh` asserts each malformed form emits exactly
  one `E0003`, no `E0102`, and no `E0701`.

## M2-R2-02 — Nesting double-count (MAJOR)

Problem: blocks and `if` expressions were counted in both `parseExpression`
and their own parser routines. 256 nested blocks worked; 257 failed, and the
E0103 was followed by an E0101 cascade.

Fix: `src/frontend/parser.cpp` counts nesting once per syntactic construct:
`if`, parenthesized expression, block expression, and call. `parseExpression`
and `parseBlock` no longer increment. Once aborted by E0103, `parseBlock`
suppresses its expected-`}` follow-on diagnostic.

Evidence:
- Contract tests: 256 and 512 nested blocks accepted; 513 and 600 emit exactly
  one `E0103` with no `E0101`.
- 100k unary/additive expressions remain accepted under the sanitizer matrix.

## M2-R2-03 — Exact-100 diagnostic cap (MINOR)

Problem: the 100th ordinary diagnostic was replaced by `E0705`.

Fix: `src/frontend/diagnostic.cpp` retains 100 ordinary diagnostics. The 101st
replaces the 100th with `E0705`.

Evidence:
- 99 → 99 ordinary.
- 100 → 100 ordinary, no `E0705`.
- 101 → 99 ordinary + final `E0705`.
- Covered by `testDiagnosticCapBoundaries()` and the shell contract.

## M2-R2-04 — Excluded features reported as E0101 (MINOR)

Problem: array literals, struct literals, paths and `else if` produced E0101
instead of a single E0701, or left a trailing E0101.

Fix: `src/frontend/parser.cpp` recognizes these forms, emits one `E0701`, and
skips the balanced construct. `else if` skips the whole chained else-if so no
outer-else E0101 is produced. Struct literals are recognized where expressions
are allowed, while keeping `if condition { ... }` unambiguous.

Evidence: contract cases assert exactly `["E0701"]` for `[1, 2]`,
`p { x: 1 }`, `a::b`, and `else if`.

## M2-R2-05 — String `\'` accepted (MINOR)

Problem: string literals accepted `\'`, although the string escape set is
`\\`, `\"`, `\n`, `\r`, `\t`, `\0`, `\u{HEX}`.

Fix: `src/frontend/lexer.cpp` uses context-aware `consumeEscape`. Strings reject
`\'` with `E0003` and consume through the closing quote so no String token
reaches the parser. Character literals still accept `\'`.

Evidence:
- `"\'"` → one `E0003`, no `E0701`.
- `"\\"`, `"\""`, `'\''` remain valid.
- Unit and contract cases cover all four.

## Rerun

`reports/m2/run_checks.sh`: 49/49 checks pass, 0 failures.
Nine configurations, 8/8 tests each. clang-format, clang-tidy, sanitizer
instrumentation, clean-shell CTest and `git diff --check` pass.

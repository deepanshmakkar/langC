# M2 Round 3 — Implementer Fixes

Review verdict: `NEEDS_CHANGES` — 0 critical, 1 major, 1 minor.
Full review: `reports/m2/REVIEW_ROUND_3.md`.

## M2-R3-01 — Nesting-cap recovery cascades (MAJOR)

Problem: `E0103` set `aborted_`, but callers still emitted follow-on diagnostics:

| Context | 513 / 600 result |
|---|---|
| function-body blocks | exactly `E0103` |
| `let` initializer | `E0101` + `E0103` |
| `return` expression | `E0101` + `E0103` |
| parenthesized expression | 98 × `E0101` + `E0103` + `E0705` |
| nested calls | 98 × `E0101` + `E0103` + `E0705` |
| nested `if`/`else` | 98 × `E0701` + `E0103` + `E0705` |

Fix in `src/frontend/parser.cpp`:
- `Parser::error()` returns immediately when `aborted_` is set. `enterNesting()` emits
  `E0103` before setting `aborted_`, so the cap diagnostic is preserved.
- `Parser::expect()` returns false without matching or emitting when aborted.
- `parseLet` and `parseReturn` return early after an aborted expression, before
  `expect(Semicolon)`/`synchronizeStatement`.
- Call postfix and parenthesized primary skip `expect(RParen)` when aborted while
  still balancing `leaveNesting()`.
- `parseIf` returns an error node after an aborted condition or then-block, without
  parsing `else` or emitting the missing-else `E0701`.
- Existing `parseBlock` abort guards remain.

Evidence:
- 256 and 512 accepted in all six contexts.
- 513 and 600 produce exactly `["E0103"]` in all six contexts, with no `E0101`,
  `E0701`, or `E0705`.
- 100k unary/additive stress tests remain rc0 under the full matrix.

## M2-R3-02 — Contract coverage gap (MINOR)

Problem: the shell contract only asserted `E0103` presence for one 600-brace
case, and exact codes only for function-body blocks. Cascades in let/return/paren/
call/if were untested.

Fix: `tests/m2/frontend_contract_test.sh` now generates exact-code assertions for
six contexts — function-body block, `let` initializer, `return`, parentheses,
nested calls, nested `if`/`else` — at 256, 512, 513 and 600 levels. It asserts
rc0/empty diagnostics at 256/512 and exactly `["E0103"]` at 513/600.

## Rerun

`reports/m2/run_checks.sh`: 49/49 checks PASS, 0 failures.
Nine configurations, 8/8 tests each. clang-format, clang-tidy, sanitizer
instrumentation, clean-shell CTest and `git diff --check` pass.

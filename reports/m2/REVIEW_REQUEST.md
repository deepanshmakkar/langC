# M2 independent review request — round 4

MILESTONE: M2 — frontend (source manager/spans, UTF-8 validation, lexer with retained trivia, parser, AST, human/JSON diagnostics)

BASE COMMIT: `7137cf9` (`docs(m1): record clean post-commit verification`)
EXACT DIFF: `reports/m2/M2.diff` (regenerated from the current working tree; includes untracked M2 files)
WORKING TREE: uncommitted M2 changes; no M2 commit exists yet.

## Previous rounds
- Round 1 `NEEDS_CHANGES` (1 critical, 1 major, 3 minor): `reports/m2/REVIEW_ROUND_1.md`; fixes: `reports/m2/FIXES_ROUND_1.md`.
- Round 2 `NEEDS_CHANGES` (0 critical, 2 major, 3 minor): `reports/m2/REVIEW_ROUND_2.md`; fixes: `reports/m2/FIXES_ROUND_2.md`.
- Round 3 `NEEDS_CHANGES` (0 critical, 1 major, 1 minor): `reports/m2/REVIEW_ROUND_3.md`; fixes: `reports/m2/FIXES_ROUND_3.md`.

Round-3 findings are fixed:
- M2-R3-01: `Parser::error`/`expect`/`unsupported` suppress follow-on diagnostics after `E0103`; `parseLet`, `parseReturn`, call/paren postfix, and `parseIf` return before their follow-on checks. 256/512 accepted and 513/600 exactly `["E0103"]` in function blocks, let, return, parens, calls and nested if/else.
- M2-R3-02: contract covers exact diagnostic codes for those six contexts at 256/512/513/600.

All round-2 findings are also fixed:
- M2-R2-01: complete quoted char candidates with a closing quote are one `E0003`; `'a'` is Char, `'a` is Lifetime.
- M2-R2-02: nesting is counted once per block/if/group/call; 512 nested blocks accepted, 513 and 600 emit exactly one `E0103` without an E0101 cascade.
- M2-R2-03: 100 diagnostics retained; the 101st produces 99 ordinary + final `E0705`.
- M2-R2-04: arrays, struct literals, paths and `else if` emit exactly one `E0701`.
- M2-R2-05: strings reject `\'` with one `E0003`; valid string/char escapes remain valid.

This is a fresh review context. Independently inspect the exact diff and current files; do not trust the closure claims above.

## Required review
Verify the M2 gate in `SCOPE.md` and relevant M2 requirements in `spec/compiler_toolchain_spec_v2_1/`:
- source manager/spans, strict UTF-8, byte/line/Unicode-column positions and tab stops;
- lexer: accepted tokens, retained trivia, numeric/string/char/escape rules, hard source/token limits;
- parser/AST: accepted MVP subset only, no silent acceptance of valid v2.1 features outside it, non-associative comparisons, recovery with 512 nesting and 100-record cap;
- diagnostics: schema/sort/exit behavior for human and JSON;
- `langc check` frontend-only; `build`/`run` explicitly unavailable until M4; M1 version/help preserved;
- tests: positive, negative, JSON/exit contracts, golden, fuzz smoke, owner matrix;
- no M2+ semantic/codegen implementation.

## Evidence
- `reports/m2/checks.tsv` — 49/49 checks PASS, 0 failures, after the final round-2 fixes.
- `reports/m2/test_counts.tsv` — 9 configurations × 8/8 tests.
- `reports/m2/logs/` — configure/build/ctest/quality/hard-limit logs; `preflight/` holds earlier debug/fix logs.
- `reports/m2/run_checks.sh` — reproducible matrix/quality gate.
- `reports/m2/REVIEW_ROUND_1.md`, `reports/m2/FIXES_ROUND_1.md`, `reports/m2/REVIEW_ROUND_2.md`, `reports/m2/FIXES_ROUND_2.md`, `reports/m2/REVIEW_ROUND_3.md`, `reports/m2/FIXES_ROUND_3.md`.
- `tests/m2/frontend_contract_test.sh`, `tests/m2/golden_test.sh`, `tests/fuzz/frontend_fuzz_smoke.cpp`.
- `README.md`, `PROJECT_LEDGER.md` — current M2 state.

## Known limitations
- GitHub-hosted CI was not executed; its YAML parses and the equivalent local owner-environment matrix passes.
- M2 is frontend-only: semantic analysis/type checking (M3) and code generation (M4) are intentionally absent.
- Limits 16 MiB, 1,000,000 tokens, 512 nesting and 100 diagnostics are enforced and tested; error nodes stay inside the frontend AST and are not passed to codegen.

## Verdict
Return exactly one:
- `PASS` — all M2 gates evidenced, no unresolved in-scope findings.
- `NEEDS_CHANGES` — each finding with severity, file:line, spec reference, evidence, correction, acceptance check.
- `OWNER_BLOCKER` — genuine owner decision/scope/semantic conflict or unavailable/invalid build/review capability.

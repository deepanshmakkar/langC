I'll start by reading the review request and prior round findings.Reverse-apply passes (104 diff headers = 104 status paths). Now inspecting the actual parser code.Diff matches the working tree. Now building an independent copy in `/dev/shm` (no repo writes).`/dev/shm` is wiped between tool calls, so I'll do scratch build+probes in a single invocation.Nesting-cap fixes verify correctly for the six contract contexts (my two extra probes had 513 counted levels by construction). Now the sanitizer matrix and lexer/source review.MILESTONE: M2
VERDICT: PASS
CRITICAL: 0  MAJOR: 0  MINOR: 0
FINDINGS: NONE — M2-R3-01 and M2-R3-02 verified fixed
EVIDENCE: `reports/m2/M2.diff`, `reports/m2/REVIEW_REQUEST.md`, `reports/m2/REVIEW_ROUND_3.md`, `reports/m2/FIXES_ROUND_3.md`, `reports/m2/checks.tsv`, `reports/m2/test_counts.tsv`, plus the independent runs below

## Diff / tree integrity
- `git apply --check -R reports/m2/M2.diff` → rc 0.
- `git status --porcelain` = 104 paths; `grep -c '^diff --git' reports/m2/M2.diff` = 104; path lists identical. Diff matches the exact current tree.
- No tracked repository file was modified by this review. All builds/tests were run on copies under `/dev/shm`.

## Round-3 findings

**M2-R3-01 (MAJOR, nesting cascades) — FIXED.**
Source verified: `src/frontend/parser.cpp:101-105` (`expect` returns before matching/emitting when `aborted_`), `:129-134` (`error` returns when aborted), `:112-118` (`enterNesting` emits `E0103` before setting `aborted_`), `:604` (`parseLet`), `:628` (`parseReturn`), `:783,807` (call postfix), `:927` (paren), `:1037,1042` (`parseIf`). `E0103` is emitted exactly once via `nesting_reported_`.

Independent probes (debug + ASan + UBSan), 256/512/513/600 levels in **six** contexts — function-body blocks, let initializer, return, parentheses, nested calls, nested if/else:
- 256 and 512 → rc 0, `[]` in every context.
- 513 and 600 → rc 1, exactly `["E0103"]` in every context; no `E0101`/`E0701`/`E0705` cascade.
- Extra cap paths: else-block cap → one `E0103`; call-argument cap → one `E0103`; index cap → `E0701` only. No stack overflow at 512.

**M2-R3-02 (MINOR, contract coverage) — FIXED.**
`tests/m2/frontend_contract_test.sh:321-356` generates all six contexts at 256/512/513/600 and asserts exact `[]` / `["E0103"]`. Direct run: `M2 contract checks passed`, rc 0. ctest 8/8 on debug, ASan and UBSan.

## Broad M2 gate (independent checks)
- **Source/spans/UTF-8:** overlong `C0 AF`, surrogate `ED A0 80`, `F5 80 80 80`, truncated `E2 82`, stray `80` each → rc 1, one `E0001` "source is not valid UTF-8". Valid Unicode in comments accepted. `é` outside a literal → byte span 24–26, columns `2:12-2:13` with a leading tab; human caret aligned. JSON schema/order correct; success output exactly `{"schema_version":1,"diagnostics":[]}`.
- **Lexer/trivia/limits:** trivia unit test `tests/unit/frontend_test.cpp:201-215` covers line comment, newline, block comment, parser-stream omission. Exactly 1,000,000 tokens rc 0; 1,000,001 → one `E0704`. Exactly 16,777,216 bytes rc 0; +1 → `E0704`. Diagnostic cap 99→99, 100→100, 101→100 with `E0705` last (contract); parser-error stream also caps at 100. Nesting 512 accepted / 513 `E0103`.
- **Parser/AST accepted subset:** golden rc 0; 100k unary and 100k additive rc 0; near-limit chains (999,000 unary, 499,000 additive) rc 0 under debug and ASan. Non-associativity: `1 < 2 < 3` and `1 == 2 == 3` → one `E0101`; `1 < 2 == 3` rc 0 (valid per §3 grammar). Unsupported arrays/structs/paths/else-if/while/match/loop/references/attributes/floats/chars/strings → `E0701`, never silently accepted.
- **Diagnostics/CLI:** exit 0 success, 1 source failure, 2 command/config; missing file → `langc: cannot read`, rc 2; two files / bad format → rc 2. `check` is frontend-only (`return true` in an `i32` function rc 0; no `main` rc 0). `build`/`run` → rc 2 M4 message. M1 `version`/`--version`/`--help` rc 0.
- **Quality:** debug/ASan/UBSan ctest 8/8 each; contract, golden, fuzz smoke (`frontend_fuzz_smoke` 2000 generated inputs) all pass; `clang-format --dry-run --Werror` rc 0; `clang-tidy -p build/debug` rc 0 with 0 user-code warnings; `git diff --check` rc 0.

## Residual non-blocking limitations
1. **Lifetime/char disambiguation** — `src/frontend/lexer.cpp:507-519,613-617`. The lexer treats any later apostrophe on the line as closing a malformed multi-character literal. Thus `fn f<'a>(x: &'a i32)` yields one `E0003` at the first lifetime instead of two `LIFETIME` tokens. This is consistent with the round-2 rule codified at `tests/m2/frontend_contract_test.sh:265-270` (`'a b'` → one `E0003`) and with spec/01:50's "quoted multi-character ... form is a lexical error"; lifetimes are excluded MVP syntax, so no accepted MVP program is affected. Recommend a spec/owner clarification before M7; if lifetime tokens are wanted, the identifier-run lookahead (consume the identifier, then check for an immediately following `'`) fixes it without changing `'ab'`.
2. **Excluded-feature diagnostic noise** — `a.b()` emits two `E0701` (`src/frontend/parser.cpp:823,862`); `match` emits `E0701` + `E0101`; `&'static` emits `E0701` + two `E0101`. Not nesting cascades and not silent acceptance; M7/polish item.
3. **Inner attribute inside a block** — `#![...]` in a block yields two `E0101` at the same span; top-level attributes yield `E0701` (`src/frontend/parser.cpp:332`). Only relevant if v2.1 permits block-level inner attributes; deferred with attributes.
4. **Contract test nit** — `tests/m2/frontend_contract_test.sh:290` `assert expected` is a tautology; unsupported-feature *messages* are not asserted (the exact-code asserts do pass). Non-blocking.
5. **Cap coverage nit** — the contract exercises the 100-record cap with lexer errors only; parser-error cap works (manual probe: 100 records) but is not in the contract.
6. **Intentional behavior** — `src/frontend/frontend.cpp:77-80` skips parsing entirely when the lexer reported any error, so parser diagnostics are not combined with lexical ones. This matches the contract/round-2 behavior but is worth knowing.
7. **Not re-run:** the full 49-check `run_checks.sh` matrix (9 configurations) was not re-run end-to-end; I ran the affected debug/ASan/UBSan configurations plus all quality tools, contract, golden and fuzz checks independently. The remaining configurations are the same source with different compilers/flags and are covered by `checks.tsv`/`test_counts.tsv`.
I'll start by reading the review request and previous round findings.MILESTONE: M2
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: M2-R3-01 (`src/frontend/parser.cpp:597-598`, `:617-619`, `:795`, `:933`, `:1039`), M2-R3-02 (`tests/m2/frontend_contract_test.sh:205-217`, `:317-323`)

## Independence and diff check

I read `reports/m2/REVIEW_REQUEST.md`, `reports/m2/REVIEW_ROUND_2.md`, `FIXES_ROUND_2.md`, the exact diff, and the actual frontend/tests.

```text
git status --porcelain | wc -l        -> 103 paths
git diff --stat                       -> 103 files, 11152 insertions(+), 10 deletions(-)
git apply --check -R reports/m2/M2.diff -> rc 0
```

The diff has 102 `diff --git` headers; the only status path not in it is `reports/m2/M2.diff` itself. Reverse-apply succeeding confirms the diff post-images match the working tree. I made no repository writes; all scratch work was under `/dev/shm`.

## M2-R3-01 — MAJOR: nesting-cap recovery still emits diagnostic cascades

Round-2 R2-02 is only fixed for the function-body block path. `enterNesting` emits `E0103` and sets `aborted_`, but several callers still invoke `expect`/`unsupported` afterward, producing one diagnostic per enclosing construct.

Locations:

- `src/frontend/parser.cpp:101-107` — `expect` emits `E0101` unconditionally.
- `src/frontend/parser.cpp:128-139` — `error`/`unsupported` add diagnostics unconditionally.
- `src/frontend/parser.cpp:597-598` — `parseLet` calls `expect(Semicolon)` after `parseExpression()` without an abort check.
- `src/frontend/parser.cpp:617-619` — `parseReturn` does the same.
- `src/frontend/parser.cpp:777-795` — call postfix parses arguments, then calls `expect(RParen)`.
- `src/frontend/parser.cpp:907-933` — parenthesized primary calls `expect(RParen)` after `parseExpression()`.
- `src/frontend/parser.cpp:1039` — `parseIf` emits `E0701` “if expressions without else” even when already aborted.
- Only `src/frontend/parser.cpp:529-530` and `:561` suppress the block-close `E0101`.

Independent boundary results (`build/debug/langc`, JSON):

| Context | 512 | 513 / 600 |
|---|---|---|
| Function-body blocks | rc0 `[]` | rc1 exactly `["E0103"]` |
| `let` initializer | rc0 `[]` | rc1 `{E0101:1,E0103:1}` |
| `return` expression | rc0 `[]` | rc1 `{E0101:1,E0103:1}` |
| Parenthesized expression | rc0 `[]` | rc1 100 records: `{E0101:98,E0103:1,E0705:1}` |
| Nested calls | rc0 `[]` | rc1 100 records: `{E0101:98,E0103:1,E0705:1}` |
| Nested `if`/`else` | 511/512 rc0 | 513/600: 100 records `{E0701:98,E0103:1,E0705:1}` |

This contradicts the implementer claim that 513/600 yields one `E0103` without an `E0101` cascade, and contradicts round-2 R2-02’s explicit “after `aborted_` suppress `E0101` unwinding” requirement. It also triggers `E0705` in the paren/call/if cases. No crash occurs, and 512 is correctly accepted.

Spec references:

- `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:151` — nesting capped at 512; reaching the cap produces `E0103`, not a cascade/stack overflow.
- `SCOPE.md:126-127`, `SCOPE.md:154` — nesting beyond 512 uses `E0103`.
- `reports/m2/REVIEW_ROUND_2.md` R2-02 acceptance.

Correction:

- Add a central guard so `Parser::error`/`unsupported` return immediately when `aborted_` is true. `E0103` must still be emitted first, before `aborted_` is set.
- Return early from `parseLet` after `parseExpression()` when aborted, before `expect`/`synchronizeStatement`.
- Return early from `parseReturn` likewise.
- In call postfix and parenthesized primary, skip `expect(RParen)` when aborted while still balancing `leaveNesting()`.
- In `parseIf`, after an aborted condition/then-block, skip `E0701`, else parsing, and `expect`; return an error node.
- Keep the existing `parseBlock` guards.

Acceptance:

- 512 nested constructs rc0 in all five contexts.
- 513 and 600 nested constructs exactly `["E0103"]` in all five contexts, with no `E0101`, `E0701`, or `E0705`.
- 100,000 unary/additive stress cases still rc0 under ASan/UBSan.
- Full contract suite passes.

## M2-R3-02 — MINOR: contract test does not cover the failing contexts

`tests/m2/frontend_contract_test.sh:205-217` writes 600 nested braces inside a function body and only runs `grep -q 'E0103'`; it never asserts the absence of `E0101`. `tests/m2/frontend_contract_test.sh:317-323` asserts exact codes only for the function-body construction at 256/512/513/600. There are no let/return/paren/call/if nesting tests, which is why the cascade is not caught.

Correction: replace the grep-only assertion with exact diagnostic-code assertions and add the five contexts above at 256/512/513/600.

Acceptance: the new tests fail against the current code and pass after the parser fix.

## Verification performed

From a clean copy at `/dev/shm/m2r` (repository untouched):

```text
cmake --preset debug && cmake --build --preset debug -j 14
ctest --preset debug --output-on-failure
-> 100% tests passed, 0 tests failed out of 8

cmake --preset asan && cmake --build --preset asan -j 14 && ctest --preset asan
cmake --preset ubsan && cmake --build --preset ubsan -j 14 && ctest --preset ubsan
-> 8/8 each
```

Contract/golden:

```text
bash tests/m2/frontend_contract_test.sh build/debug/langc
-> M2 contract checks passed

bash tests/m2/golden_test.sh build/debug/langc
-> M2 golden checks passed
```

Other independently verified results:

- Round-2 R2-01/R2-03/R2-04/R2-05: multi-character/empty/malformed char literals one `E0003`; string `"\'"` one `E0003`; valid escapes one `E0701`; array/struct/path/else-if exactly one `E0701`; non-associativity `E0101`.
- Diagnostic cap: exactly 100 retained, 101st replaces the 100th with `E0705`; 99 ordinary + `E0705` at 101.
- Token limit: 1,000,000 tokens lexically accepted (no `E0704`); 1,000,001 gives `E0704`.
- Source size: exactly 16 MiB accepted; 16 MiB + 1 gives `E0704`.
- UTF-8: overlong, surrogate, >U+10FFFF, and truncated sequences each give exactly `E0001`.
- Human diagnostics: `u.lang:2:12: error[E0001]`, tab expanded to four-column stops, caret under `é`; JSON `byte_start=24`, `byte_end=26`, columns 12..13.
- CLI: `version`/`--version` and `--help` rc0; `check` without `main` rc0; `check` no file/`--diagnostic-format=xml` rc2; `build`/`run` rc2 with the M4-only message.
- 100,000 unary and 100,000 additive expressions rc0 under debug, ASan, and UBSan.
- 512/513/600 nesting probes as tabulated above.

M2 gate items that passed: source/spans/UTF-8, trivia retention, lexer limits, accepted parser subset, non-associativity, exact-100 diagnostics, human+JSON schema/sorting, `check` frontend-only, `build`/`run` M4-only, M1 version/help, and sanitizer execution.

## Residual non-blocking limitations

- I did not rerun the full `reports/m2/run_checks.sh` 49-check/9-config matrix end-to-end. I ran clean debug, clean ASan, and clean UBSan CTest (8/8 each), plus contract, golden, CLI, and boundary probes.
- `clang-format`, `clang-tidy`, and GitHub CI were not independently rerun.
- Recovery noise remains for some unsupported/malformed constructs: method call `a.b()` gives two `E0701`; `match x { _ => 1 }` gives `E0701` + `E0101`; a missing closing brace gives two `E0101`; a lifetime expression gives two `E0101`. These are bounded and do not silently accept code.
- Human formatting does not render labels; labels are currently unused. `version --verbose` was not tested.
- M3/M4 behavior is absent by design.

No owner decision, spec conflict, or scope change is involved; this is an ordinary in-scope defect. The working tree was not modified.

Skipped: full 49-check/9-config harness and format/tidy/CI; risk: a matrix-only failure could still exist, though clean debug/ASan/UBSan builds and all semantic probes passed.
I'll start by inspecting the repository state, the diff, and the authoritative documents.MILESTONE: M3
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: M3R2-01 (MAJOR) `src/sema/analyzer.cpp:414-424`; M3R2-02 (MINOR) `src/sema/analyzer.cpp:468`

**M3R2-01 — MAJOR — nested directly-negated minimum literal is rejected**

- **file:line:** `src/sema/analyzer.cpp:414-424` special-cases the minimum literal only when `chain.size() == 1`; for a longer unary chain it falls through to `analyzeExpr(*base)` at `src/sema/analyzer.cpp:427`, and `analyzeInteger` rejects `2147483648` with E0002 at `src/sema/analyzer.cpp:371-378`.
- **Spec reference:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:393`: the signed minimum literal is accepted when unary minus is directly applied to the corresponding positive magnitude, and the negative constant must be formed before range-checking. `SCOPE.md:73-74` and `SCOPE.md:128-130`: the directly-negated minimum-literal exception must be implemented exactly, while runtime negation of `i32::MIN` traps.
- **Evidence:** Independent CLI probes. These valid forms all returned `rc=1`, `error[E0002]: integer literal is out of range for 'i32'` at the literal:
  - `fn main() -> i32 { -(-2147483648) }` — `1:23`
  - `- -2147483648`
  - `-(-2147483648i32)`
  - `-((-2147483648))`

  The direct forms `-2147483648`, `-0x80000000`, `-2147483648i32` correctly return `rc=0`. The current contract test covers only the direct literal and has no nested-form case (`tests/m3/semantic_contract_test.sh`).
- **Correction:** In `analyzeUnary`, detect the minimum literal at the innermost applied `Negate` regardless of how many outer unary operators exist: form `INT32_MIN` as the base, remove that negation from the remaining chain, then apply the remaining operators. Do not simply special-case `chain.size() == 1`.
- **Acceptance check:** All four nested forms above return `rc=0`; evaluating `-(-2147483648)` produces `!ok` with trap exactly `integer overflow in unary negation` (the outer runtime negation traps); direct `-2147483648` still evaluates to `INT32_MIN`; positive `2147483648` still reports E0002; add these cases to `tests/unit/sema_test.cpp` and/or the M3 contract test; all 10 CTest tests pass.

**M3R2-02 — MINOR — binary type diagnostic spans the entire enclosing expression**

- **file:line:** `src/sema/analyzer.cpp:468` passes `expression.span` to `checkBinary` while flattening the left spine (`src/sema/analyzer.cpp:453-483`).
- **Spec reference:** `spec/compiler_toolchain_spec_v2_1/06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:92-93` requires a deterministic primary span; it does not strictly require a minimal subexpression span, so this is a diagnostic-quality issue, not a gate failure.
- **Evidence:** `fn main() -> i32 { 1 + true + 2 }` reports E0301 with the caret covering `1 + true + 2` rather than just the failing `1 + true`. The argument-type diagnostic for a call correctly points at the argument.
- **Correction:** Pass the span of the current binary operation, e.g. `{current.span.byte_start, right->span.byte_end}`, instead of the root `expression.span`.
- **Acceptance check:** The E0301 caret identifies `1 + true` (or at least `true`), not the trailing `+ 2`; still exactly one E0301; JSON byte range matches the displayed span.

**Round-1 finding closure**

- M3-01 unit locals: fixed; probes `unit_local` and `unit_local_call` return E0701.
- M3-02 non-unit call statements: fixed; `nonunit_stmt` returns E0701.
- M3-03 literal range: fixed; `2147483648`, `0x80000000`, and below-range literals return E0002, not E0303. `1i64` returning E0701 is consistent with the MVP’s exclusion of non-i32 suffix forms (`SCOPE.md:146`).
- M3-04 local/parameter call shadowing: fixed; `shadow_local` and `shadow_param` return E0701.
- M3-05 iterative evaluator: fixed; independent probe evaluates 100,000-term additive and unary chains (`100001`, `100000`) without crash.
- M3-06 real call depth: fixed; `call_1024` succeeds, `call_1025` traps `call depth limit exceeded`.
- M3-07 W0001: fixed; unused parameter warns, underscore-prefixed parameter does not.
- M3-08 function-item values: fixed; function item and function argument both return E0701.
- M3-09 Release assertions: fixed; independent Release build has `-UNDEBUG`, and injecting `assert(false)` caused an abort (`rc=134`) at `tests/unit/sema_test.cpp:220`.

**Verification evidence**

- Diff: `reports/m3/M3.diff` against base `3a71f95`; reverse-apply check succeeded on a copied tree; targeted post-image comparison covered all 73 diff paths with 0 mismatches and 0 missing files.
- Independent sandbox builds: g++ Debug, Release, and ASan each passed 10/10 CTest tests. Clang/UBSan configurations were reviewed from `reports/m3/test_counts.tsv` and logs, not independently rerun.
- Evidence: `reports/m3/checks.tsv` (53 PASS), `reports/m3/test_counts.tsv` (9 configurations × 10/10), `reports/m3/run_checks.out` (0 failures), `reports/m3/logs/` (sema contract 21 PASS).
- Independent semantic probes: 73 CLI cases; only the four nested-minimum forms failed. Unsupported constructs, unit locals/calls, malformed return/if constructs, duplicate/unresolved names, W0001, JSON output, diagnostic cap, and M2 behaviours passed.
- Independent HIR/evaluator probe: HIR invariants passed for normal programs; evaluator traps for overflow, division/remainder by zero, `INT32_MIN / -1`, and runtime negation; 100k-term and call-depth cases passed without crashes.
- No codegen/MIR implementation files were added; `build`/`run` still return the M4-unavailable status.
- Repository was not modified by this review.
I'll start by understanding the repository state, the diff, and the evidence.MILESTONE: BRIDGE-R7
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 2  MINOR: 1
FINDINGS: R7-1, R7-2, R7-3

## R7-1 — MAJOR — CTFE accepts `INT32_MIN % -1` instead of trapping with E0305
- **File:** `src/sema/analyzer.cpp:402-407`; runtime control `src/sema/evaluator.cpp:315-321`.
- **Spec:** `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:297` requires CTFE to use exactly the runtime overflow/trap rules; `:393` defines checked `%` and signed-minimum-division trap semantics.
- **Evidence:** `const R: i32 = -2147483648 % -1; fn main() -> i32 { return R; }`
  - `build/debug/langc check` → rc **0** (accepted).
  - `build/debug/langc run` → rc **0**, value 0.
  - Control `-2147483648 / -1` correctly emits `E0305`.
- **Cause:** the remainder branch only rejects `b == 0`; it does not reject `a == INT32_MIN && b == -1` as `evaluator.cpp:319-321` does.
- **Correction:** reject that pair with `E0305` before computing, ideally by sharing the runtime checked-arithmetic helper. Add a contract fixture.
- **Acceptance:** `check` returns 1 with exactly one `E0305`; no `E0201`/`E0305` cascade; runtime retains the trap diagnostic.

## R7-2 — MAJOR — CTFE rejects legal minimum-literal spellings
- **File:** `src/sema/analyzer.cpp:282-285`; runtime analyzer comparison `src/sema/analyzer.cpp:668-680`.
- **Spec:** `01_LANGUAGE_SPEC.md:393` — the signed minimum literal is accepted when unary minus is directly applied to the corresponding positive magnitude, including suffixed forms such as `-128i8`.
- **Evidence:** all of these compile-time constants are rejected with `E0305 integer is not a valid i32 constant`:
  - `const R: i32 = -0x80000000;`
  - `const R: i32 = -2_147_483_648;`
  - `const R: i32 = -2147483648i32;`
  - Plain `-2147483648` is accepted.
  - The same runtime expression `fn main() -> i32 { return -0x80000000; }` compiles successfully.
- **Cause:** CTFE special-cases only the exact text `"2147483648"`; runtime uses `parseLiteral()` and checks `literal.magnitude`.
- **Correction:** use `parseLiteral()`/magnitude checking in CTFE, matching `analyzeUnary`, and preserve the suffix/underscore/hex forms.
- **Acceptance:** all four spellings produce the correct `INT32_MIN` value; positive out-of-range and invalid suffixes remain errors; add evaluator agreement fixtures.

## R7-3 — MINOR — module `const` type-mismatch diagnostic points at the root file/span
- **File:** `src/sema/analyzer.cpp:233-238` restores `current_file_` before the check at `:245-246`; `add()` falls back to `source_.path()` at `:191-193`.
- **Spec:** `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:78-90` and `:169-190` require the diagnostic’s real module path plus correct line/column in human and JSON output.
- **Evidence:** module `mods/badconst.lang` with `pub const BAD: bool = 5;`, root:
  ```lang
  use mods::badconst::BAD;
  fn main() -> i32 { return 0; }
  ```
  produces `use_bad.lang:2:3: error[E0301]` and reproduces the root `fn main` snippet. Expected location is `mods/badconst.lang:2` at the `BAD` declaration. The same root-file fallback affects duplicate const/function diagnostics emitted from `indexConsts`/`indexFunctions`.
- **Correction:** perform the declared-type check while `current_file_` is still the definition file, or pass the definition file explicitly to `add()`. Add a module-const type-mismatch span assertion.
- **Acceptance:** human and JSON report `mods/badconst.lang`, line 2, with the `BAD` span; no root snippet; root const diagnostics unchanged.

## Verified fixed
- **F1:** diamond graph (`common` imported by `da` and `db`) compiled and ran; no false `E0202`; contract diamond fixture passes.
- **F2:** implicit-root child cycle produced exactly one `E0204`; contract root-self and declared-root `crate` cases pass.
- **F3:** `let g: i32 = g();` with an imported outer `g` compiled and ran 5; contract initializer-shadow fixture passes.
- **F4:** declared-root `main()` compiled and ran 3; contract declared-main fixture passes.
- Contract independently executed: **54/54, 0 failures** from a writable `$HOME` cwd against `build/debug/langc`.
- Diff identity holds: `Bridge.diff` sha256 `e348c3f180560ff3bf7c120d4bdec4849968702136f81c6baaa31f5a348c9159` matches `reports/bridge/diff.sha256`; staged diff excluding `diff.sha256` is byte-identical; no unstaged changes; `git diff --cached --check` rc 0.
- Evidence inspected: `reports/bridge/checks.tsv` 61 PASS rows, `reports/bridge/test_counts.tsv` 9 configurations × 15/15, `reports/bridge/run_checks.out` 0 failures.
- Prior corrections spot-checked through the 54-check contract and code inspection: module const rewrite/import/visibility, private const E0203/span, root crate imports, one-limit/cascade suppression, lexical local scoping, root cycle identity, JSON module spans, declared-root main target.

## Not independently executed / residual risk
Full 61-check matrix, 9-configuration sanitizer/CTest runs, clang-tidy and formatting were not rerun in this read-only environment; only the recorded logs were inspected. R7-1 silently accepts an invalid CTFE operation, and R7-2 rejects legal constants, so the bridge should not be accepted until both are fixed and re-tested. The 43-hop binary-chain `E0703` boundary remains a known evaluator-depth observation, consistent with the total-expression-recursion wording in `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:152`; it is not counted as a new finding. No repository file was modified.
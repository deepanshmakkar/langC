I'll start by verifying the diff identity and scope, then inspect the affected source.I found a suspicious unchecked upper bound in the CTFE unary negation. Let me reproduce it independently.MILESTONE: BRIDGE-R8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: R8-1, R8-2

**R8-1 MAJOR — CTFE unary negation misses the upper overflow bound**
- `/home/debianuser/projects/compiler/src/sema/analyzer.cpp:312-316`: `const std::int64_t value = -static_cast<std::int64_t>(operand->integer); if (value < std::numeric_limits<std::int32_t>::min()) { add("E0305", ...); ... } return ConstValue{TypeKind::I32, static_cast<std::int32_t>(value), false};`
- For `operand->integer == INT32_MIN`, `value == +2147483648`, the lower-bound test is false, and the cast silently wraps. Runtime `applyUnary` traps in `/home/debianuser/projects/compiler/src/sema/evaluator.cpp:274-279`.
- Spec: `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:297` (ordinary-semantics trap is E0305) and §10.1:393 (checked unary minus).
- Evidence (independent Debug build): `const B: i32 = -(-2147483648);` check rc 0, zero diagnostics, run rc 9 (`B == INT32_MIN`); `const B: i32 = --2147483648;` check rc 0, run rc 11; `const A: i32 = -2147483648; const B: i32 = -A;` check rc 0, run rc 7; runtime equivalent `fn main() -> i32 { let a: i32 = -2147483648; return -a; }` traps rc 132 (`E0801` signal 4).
- Correction: reject `operand->integer == INT32_MIN` (or also test `value > INT32_MAX`) with exactly one E0305; no cascade.
- Acceptance: all three `-A` forms check rc 1 with exactly one E0305; value-returning variants do not build; the four legal minimum literal spellings still evaluate to INT32_MIN and runtime trap behavior is unchanged. Add these to `tests/bridge/bridge_contract_test.sh`.

**R8-2 MINOR — minimum-literal regression can false-pass**
- `/home/debianuser/projects/compiler/tests/bridge/bridge_contract_test.sh:290-294`: the loop runs `run` and asserts `expect "min literal $spelling" 1 $?`. `run` also returns 1 for compile errors (verified: rejected `%` case returns rc 1), and stderr is never checked, so the pre-fix E0305 rejection would satisfy the test.
- Evidence: invalid `const R: i32 = 2147483648; fn main() -> i32 { if R < -2147483647 { return 1; } else { return 0; } }` yields rc 1, indistinguishable from the expected assertion.
- Spec/gate reference: `AGENTS.md` Required Milestone Loop step 2 (regression evidence must prove the corrected behavior) and round-7 acceptance “all four spellings equal INT32_MIN”.
- Correction: expect a distinguishing value (e.g. 3) and assert empty stderr, as the independent equality check already does.
- Acceptance: the test fails against a build that rejects any minimum spelling and passes only when the program runs and returns the distinguishing value.

**Verified fixed / clean**
- R7-1: `INT32_MIN % -1` → check rc 1, exactly one E0305 “constant remainder overflows” (`analyzer.cpp:424-426`); named-constant form also one E0305; runtime `% -1` still traps rc 132.
- R7-2: all four minimum spellings (`-0x80000000`, `-2_147_483_648`, `-2147483648i32`, `-2147483648`) check rc 0 and return rc 3 for `if M == -2147483648 { 3 } else { 4 }`; positive `2147483648` → one E0305; `-2147483648u32` → E0701.
- R7-3: module `mods/badconst.lang` `pub const BAD: bool = 5;` reports `/home/debianuser/r8-work/mods/badconst.lang:2:5` E0301 in human and JSON (`"line":2`), module snippet only, no root path.
- F1–F4 remain fixed: contract 66/66 PASS, 0 FAIL, rc 0; `reports/bridge/logs/bridge-contract.log` matches.
- Diff identity: staged diff sha256 `a800ffd9f7de27867bfd28588033370a702cefc8938835c9a4d6e15f99626ad3` equals `reports/bridge/diff.sha256`; `git diff --cached --check` rc 0; no unstaged/untracked changes.

EVIDENCE:
`reports/bridge/Bridge.diff`, `reports/bridge/diff.sha256`, `reports/bridge/checks.tsv` (61/61 PASS), `reports/bridge/test_counts.tsv` (9 × 15/15), `reports/bridge/run_checks.out` (0 failures), `reports/bridge/logs/bridge-contract.log` (66 PASS/0 FAIL), `reports/bridge/FIXES_ROUND_7.md`, `reports/bridge/REVIEW_ROUND_7.md`.
Out-of-tree ctest: 12/15; the three failures are environment-only (`langc_m4_e2e`/`langc_m4_differential` hit read-only repo `.tmp`; `langc_version_contract` expects “unversioned” outside a git work tree). Copied M4 tests pass 57/57 and 9/9.

Did not re-review unchanged modules beyond the bridge diff; no owner decision is needed for R8-1/R8-2.
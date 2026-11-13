# M3 independent review — round 3

I'll start by establishing the repository state and verifying the diff applies cleanly.MILESTONE: M3
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 2
FINDINGS: M3R3-01, M3R3-02
EVIDENCE: `reports/m3/M3.diff` (75 paths; independent post-image cmp 75/75), `reports/m3/checks.tsv` (53 PASS), `reports/m3/test_counts.tsv` (9 configs ×10/10), `reports/m3/run_checks.out` (0 failures), `reports/m3/logs/sema-tests.log`, `reports/m3/logs/sema-contract.log`; independent Debug/Release/ASan CTest 10/10, contract 23/0, M2 contract/golden/fuzz rc0, CLI/E0301/JSON/cap/order/deep-chain probes, and HIR-shape probe.

**M3R3-01 — MINOR**
- File: `src/sema/analyzer.cpp:425,435` — after the minimum-literal exception consumes the innermost `Negate` (`--remaining`), the loop still indexes `chain[chain.size() - 1 - applied]`, so it re-applies the consumed innermost node and never lowers the outermost negations.
- Spec: `01_LANGUAGE_SPEC.md:393`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:34-38`; SCOPE M3 typed-HIR gate.
- Evidence: HIR for `fn main() -> i32 { -(-2147483648) }` is one `Unary` with span `[21,32]`, text `-2147483648` (the inner minus), not the outer `-`; `- - -2147483648` produces runtime `Unary` spans `[21,34]` and `[23,34]`, omitting the outermost minus. The evaluator still traps because any runtime negation of `INT32_MIN` traps, so `test_nested_min_literal` passes without checking HIR shape/spans.
- Correction: use `chain[chain.size() - 2 - applied]` after `--remaining` (or pop the consumed innermost node before lowering), and add a HIR-span assertion.
- Acceptance: for `-(-2147483648)`, the runtime `Unary` starts at the outer `-`; for triple negation, the two runtime nodes carry the middle and outer spans; direct `-2147483648` remains a single `Integer`; evaluator still traps `integer overflow in unary negation`.

**M3R3-02 — MINOR**
- File: `src/frontend/parser.cpp:454,470` — `parseType(false)` is used for `let` annotations as well as parameters, but its unit rejection message is hard-coded as `"unit parameters"`.
- Spec: `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md` §5.2 (E0701 diagnostic quality); SCOPE unit-local restriction.
- Evidence: `fn main() -> unit { let x: unit = (); }` reports E0701 at `unit` with `unsupported in this MVP: unit parameters`, although this is a local binding.
- Correction: pass a type-position/context string, or emit a neutral message such as `unit is not permitted in this position` / `unit locals are unsupported`; keep the parameter-specific text for parameters.
- Acceptance: same E0701 code and `unit` span; local message no longer mentions parameters; `fn f(x: unit)` still reports the parameter-specific message.

All prior round-1/2 findings are behaviorally closed, and no ill-typed or unsupported construct reached HIR in the independent checks. The remaining issues are in-scope and actionable, so this round is not PASS.

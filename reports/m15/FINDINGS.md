# M15 cumulative findings register

Authority: owner `m13545`; base `2e98b01d30c4f388d4d30d59169c249b199af10e`. Milestone: M15. This register records every actionable defect/evidence gap found during implementation or review. Status values: OPEN, FIXED, AUTOMATED_VERIFIED, INDEPENDENTLY_CLOSED, DISPUTED_WITH_EVIDENCE. No finding is waived.

## Implementer audit findings

| ID | Status | Finding | Root cause | Correction | Acceptance check |
|---|---|---|---|---|---|
| M15-A01 | AUTOMATED_VERIFIED | `fmt` and `test` commands are absent from the CLI command set. | Driver only dispatches check/build/run. | Implement both commands with normative options, exits and deterministic output. | CLI golden tests for every command, option and invalid combination; `reports/m15/tooling-test.log`. |
| M15-A02 | AUTOMATED_VERIFIED | `--time-passes`, `--dump-sched-dag` and `-g` are absent or not user-selectable. | Options struct/driver exposes only dump-passes and no-sched; scheduler dump is env-only; CFI is always emitted but no line tables. | Add options, validation, stderr timing, DAG dumps and `-g` DWARF line tables. | `reports/m15/tooling-test.log`, `reports/m15/DEBUG_INFO.md`; live GDB not claimed (D16). |
| M15-A03 | AUTOMATED_VERIFIED | Formatter idempotence/comment trivia and test isolation have no automated evidence. | No formatter/test runner implementation. | Implement canonical formatting and subprocess test dispatch; add fixtures. | `tests/m15/tooling_test.sh` checks golden formatting, idempotence, leading/trailing comments, deterministic test reporting and trap isolation; `reports/m15/tooling-test.log`. |
| M15-A04 | AUTOMATED_VERIFIED (D16-bounded) | Profiling workflow has no tested instructions or benchmark. | No M15 profiling artifact; live perf unavailable (ENVIRONMENT_BLOCKED). | Add documented `perf` command sequence, prerequisites and reproducible instructions. | `reports/m15/PROFILING.md` with commands/prerequisites; live perf output explicitly not claimed. |

## Reviewer findings

| ID | Status | Finding | Root cause | Correction | Acceptance check |
|---|---|---|---|---|---|
| M15-R01 | FIXED | `fmt` invalid syntax diagnostics dropped. | Formatter command parsed source without printing diagnostics. | Print parser diagnostics and preserve nonzero exit. | `tests/m15/tooling_test.sh` invalid-syntax check; `reports/m15/tooling-round2.log`. |
| M15-R02 | FIXED | Default `run` timeout was 30s instead of unlimited. | Test default timeout leaked into run. | Only `test` gets default 30s; explicit `--timeout` still accepted. | `tests/m15/tooling_test.sh`; `reports/m15/tooling-round2.log`. |
| M15-R03 | FIXED | `-g` accepted but ignored; debug info always emitted. | Emitter had no debug_info parameter. | Thread `debug_info` through emitAssembly/Emitter; gate `.file`/`.loc`; test no-`-g` absence. | `tests/m15/tooling_test.sh`, `reports/m15/DEBUG_INFO.md`, `reports/m15/tooling-round2.log`. |
| M15-R04 | FIXED | `fmt` accepted one path instead of `PATH...`. | Driver stored one path. | `Options::paths`; loop over all paths; multi-path golden test. | `tests/m15/tooling_test.sh`, `reports/m15/tooling-round2.log`. |
| M15-R05 | FIXED | `#[test]` was not validated for extern/non-unit/params. | Parser/sema did not check attributes against signature. | Reject in parser/sema with E0101. | `tests/m15/tooling_test.sh` invalid-attribute check; `reports/m15/tooling-round2.log`. |
| M15-R06 | FIXED | Formatter had no 100-column wrapping. | Renderer tracked indentation but not column width. | Track current column and wrap at 100; golden long-line test. | `tests/m15/tooling_test.sh`, `reports/m15/tooling-round2.log`. |
| M15-R07 | FIXED | Trailing comments after terminators rendered as leading. | Comment trivia was reordered before token-driven line breaks. | Attach trailing comments to preceding token and emit on same line; golden check. | `tests/m15/tooling_test.sh`, `reports/m15/tooling-round2.log`. |
| M15-F01 | FIXED | `--module-root` rejected `test`. | Command guard omitted test. | Add test to allowed set. | `tests/m15/tooling_test.sh`; full CTest 33/33. |
| M15-F02 | FIXED | `--opt` rejected `test`. | Command guard excluded test. | Allow test. | `tests/m15/tooling_test.sh`; full CTest 33/33. |
| M15-F03 | FIXED | `--no-sched` rejected `test`. | Command guard excluded test. | Allow test; backend enforcement remains. | `tests/m15/tooling_test.sh`; full CTest 33/33. |
| M15-F04 | FIXED | `version --verbose` unhandled. | No version option path. | Handle --verbose in version command. | `langc version --verbose`; version contract test. |

Reviewer round2: `reports/m15/reviewer-round2.txt` (`del_mx3cj7ys_l0lc`, NEEDS_CHANGES, 0 critical/5 major/2 minor) fixed by M15-R08..R12.
Reviewer round3: `reports/m15/reviewer-round3.txt` (`del_mx3hrily_p3kl`, NEEDS_CHANGES, 0 critical/2 major/2 minor) fixed by M15-F01..F04 above.
M15 accepted by owner on 2026-11-30. Live GDB/perf remain ENVIRONMENT_BLOCKED under D16 and are not claimed.

## Evidence index

- Authority: `SCOPE.md` §12 M15 decision and D16 amendment, `research/DECISION_LOG.md` D15/D16, `PROJECT_LEDGER.md` D15/D16, `reports/m15/OWNER_BLOCKER.md`.
- Plan: `reports/m15/IMPLEMENTATION_PLAN.md`.
- Normative gate: `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:106-110`.

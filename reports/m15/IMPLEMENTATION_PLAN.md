# M15 implementation plan

Base: `2e98b01d30c4f388d4d30d59169c249b199af10e` (M14 accepted). Owner `m13545` authorized M15; owner `m14065` (D16) bounded M15. Normative gate: `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:106-110`, amended for this milestone by `reports/m15/OWNER_BLOCKER.md`. M1–M14 and the M13 source subset remain frozen; M16 is not authorized.

## D16 boundary

Live GDB stepping/stack traces and usable runtime `perf` output are ENVIRONMENT_BLOCKED (no GDB/perf, `perf_event_paranoid=2`, no sudo) and are NOT claimed passed. Authorized substitutes: static line-table/CFI/source-correspondence verification and documented profiling commands/prerequisites. Only tooling/CLI explicitly named in §9.2 is authorized; full spec 06 §2–§3 is not authorized by reference.

## Scope

Implement the existing M15 definition without expanding the accepted source language:
1. CLI/tooling: complete `fmt` and `test` commands, `--dump-passes`, `--time-passes`, `--dump-sched-dag`, `-g`, JSON diagnostics, option validity and golden tests.
2. Debug information: DWARF line tables and call-frame information for the accepted native subset, with static line-table/CFI/source-correspondence evidence; live GDB is not claimed.
3. Formatter: deterministic canonical output for the accepted grammar, exact comment trivia preservation/attachment, `--check` and idempotence tests.
4. Test runner: `#[test]` discovery in deterministic order, one subprocess per test, trap isolation, timeout and status reporting.
5. Profiling: documented `perf` workflow and reproducible prerequisites; live `perf` output is not claimed.
6. Evidence: cumulative finding register, six-config regressions, CLI golden tests, mutations, post-review freeze and independent reviewer verdict.

## Dependency order

1. Record authority and read the relevant normative sections; establish this plan and `reports/m15/FINDINGS.md`.
2. Reuse existing frontend spans/diagnostics and backend CFI/source-location plumbing. Extend driver options/validation and pass/timing dumps.
3. Implement formatter and test runner in the driver; keep command boundaries and exit codes normative.
4. Add `-g` line-table emission and GDB evidence for the native backend; preserve CFI.
5. Add test runner/cli/debug/profiling fixtures and golden outputs; automate checks.
6. Run build, all regressions, golden tests, mutations and evidence integrity; fix every root cause.
7. Fresh independent reviewer round(s) against the exact frozen diff; then ledger, commit and post-commit checks.

## Non-goals

No M16 fuzzing/benchmark-release milestone, no new source-language constructs, no full DWARF variable/type metadata, no CLI `--allocator=` expansion, no change to normative specification files.

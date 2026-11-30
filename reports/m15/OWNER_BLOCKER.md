# M15 owner blocker B05 — RESOLVED

Status: RESOLVED by owner decision `m14065`.

Original gate: `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:106-110` requires live GDB source stepping/stack traces and usable profiling output.

Environment limitation: no `gdb`, no `perf`, `perf_event_paranoid=2`, no sudo. The original live-debugging and profiling executions cannot be evidenced in this environment.

Owner decision `m14065` authorizes bounded substitutes:
- Debug info: static line-table/CFI verification, correct source/function/code correspondence and structural/consistency checks.
- Profiling: documented commands, explicit prerequisites and reproducible instructions for suitable environments.

These substitutes do not establish live GDB stepping or usable runtime perf output; M15 must not claim those original gates passed.

CLI scope: only the tooling/CLI explicitly named in the authoritative M15 definition is authorized. Full spec 06 §2–§3 is not authorized by reference. Any unavoidable conflict must be documented and escalated separately.

Records: `SCOPE.md` §12, `research/DECISION_LOG.md` D16, `PROJECT_LEDGER.md`, `reports/m15/FINDINGS.md`, `reports/m15/IMPLEMENTATION_PLAN.md`.

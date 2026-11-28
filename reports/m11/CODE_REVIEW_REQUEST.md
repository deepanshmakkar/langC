# M11 independent review request

## Mandatory handoff prompt

You are the independent reviewer for milestone M11 in `/home/debianuser/projects/compiler`. Review the exact uncommitted diff against base/HEAD `b542756adbdac5b17e70e6ef660e31f7873dc2fd`.

Read `AGENTS.md`, `reports/m11/PRE_REVIEW_AUDIT.md`, `reports/m11/IMPLEMENTATION_PLAN.md`, `reports/m11/GATE_RESULTS.tsv`, and the relevant normative clauses in `spec/compiler_toolchain_spec_v2_1/04_X86_64_BACKEND_SPEC.md`, `spec/compiler_toolchain_spec_v2_1/06_DRIVER_AND_CLI_SPEC.md`, and `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md`.

The exact source/test/report diff is `reports/m11/current.diff`; file hashes and sizes are `reports/m11/DIFF_MANIFEST.tsv`. Generated native executables are ignored and reproducible; text asm/MIR/ELF inspection and logs are included. `.opencode/` is unrelated user content and is excluded.

Independently inspect the implementation and evidence; do not trust implement summaries or claims. Review both new defects and every prior closure M11-001 through M11-015, including same-block dominance/tied reads, scalar and fat-pair phi semantics, checked arithmetic/division/shift trap ordering, width and operand-form verification, pseudo removal before final assembly, frame alignment, CLI emit/run behavior, M12 rejection boundaries, and proof that generated integer binaries do not use LLVM. Verify that all emitted machine instructions have descriptor entries and tests. Check that M13 allocation/scheduling and M12 ABI/SSE2/calls are not falsely claimed.

Primary source: `include/langc/backend/machine_ir.h`, `include/langc/backend/x86_64.h`, `src/backend/machine_ir.cpp`, `src/backend/x86_64.cpp`, `src/driver/main.cpp`, `runtime/src/runtime_math.cpp`, `CMakeLists.txt`. Primary tests: `tests/unit/machine_ir_test.cpp`, `tests/m11/native_test.sh`, `tests/m11/no_llvm_test.sh`, `tests/m11/evidence.sh`, `tests/m11/gates.sh`, `tests/m4/end_to_end_test.sh`.

Primary evidence: `reports/m11/GATE_RESULTS.tsv`, `reports/m11/GATE_RESULTS.tsv.commands`, `reports/m11/unit-debug.log`, `reports/m11/descriptor-inventory.tsv`, `reports/m11/emitted-corpus-debug.mir`, `reports/m11/native-final.log`, `reports/m11/no-llvm.log`, `reports/m11/evidence-debug.log`, and final configure/build/CTest logs for Debug, Release, ASan, UBSan, ASan+UBSan and GCC.

You are read-only. Do not edit, write, stage or commit repository files. Return exactly one verdict: `PASS`, `NEEDS_CHANGES`, or `OWNER_BLOCKER`. Use the compact output required by `AGENTS.md`:

```text
MILESTONE: M11
VERDICT: PASS | NEEDS_CHANGES | OWNER_BLOCKER
CRITICAL: <n>  MAJOR: <n>  MINOR: <n>
FINDINGS: <IDs + file:line, or NONE>
EVIDENCE: <report paths>
```

Put detailed reasoning in the review result. Every `NEEDS_CHANGES` finding must include severity, `file:line`, normative spec reference, concrete evidence, root cause/correction and an acceptance check. Ordinary defects are not owner blockers. Do not waive failed checks or alter scope.

## Dispatch metadata

- Round: 5 (fresh re-review; rounds 1–3 failed delivery without verdict, round 4 returned NEEDS_CHANGES F1–F3)
- Approved route: owner decision `m04022`, `opencode-go/beam-free` (Reflection Beam 1.0 501B A23B), requested and accepted reasoning `xhigh`
- Base/HEAD: `b542756adbdac5b17e70e6ef660e31f7873dc2fd`
- Tree state at dispatch: unstaged implementation; no commit
- Reviewer result destination: `reports/m11/review-round-5.md` (written by implementer from delegate output)
- Prior result: `reports/m11/review-round-4.md`; remediation M11-016..018 in `reports/m11/IMPLEMENTATION_PLAN.md`
- Required next action after `NEEDS_CHANGES`: implementer fixes all in-scope findings, reruns affected gates/regressions, and dispatches a fresh reviewer context against the new exact diff.

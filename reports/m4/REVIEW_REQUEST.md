# M4 independent review request — round 4

- Milestone: **M4 — first executable through LLVM**
- Base commit: `65eaafdd2849`
- Diff: `reports/m4/M4.diff` (exact working-tree diff; generated after all round-1, round-2 and round-3 fixes)
- Evidence: `reports/m4/README.md`, `reports/m4/checks.tsv`, `reports/m4/test_counts.tsv`, `reports/m4/run_checks.out`, `reports/m4/logs/`, `tests/m4/end_to_end_test.sh`, `tests/unit/ssa_test.cpp`
- Gate: 60/60 checks PASS, 9 configurations × 14/14 tests; M4 end-to-end 57 checks; differential 9 checks; ASan/UBSan generated executables pass.
- Scope: `SCOPE.md` M4 and CLI sections; normative spec `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:40-44`, `01_LANGUAGE_SPEC.md:510-522`.

Please review the exact diff, not claims. Require:
1. project-owned MIR, initialization analysis, explicit verified no-op borrow/drop, typed SSA + verifier; no AST-to-LLVM shortcut;
2. CLI/exit-code/entry/Runtime/link contracts above;
3. generated ELF PIE and signals/traps;
4. no M5+ scope, no regression in M1–M3;
5. all evidence and limits accurately stated.

Return exactly one verdict: `PASS`, `NEEDS_CHANGES`, or `OWNER_BLOCKER`; findings with severity, file:line, spec reference, evidence, correction and acceptance check. Do not edit the repository.

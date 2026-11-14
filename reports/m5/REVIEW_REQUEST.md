# M5 independent review request

Base commit: `3d460a165824` (bridge accepted; clean tree at review start).
Milestone: M5 — MIR and ownership baseline.
Normative scope: `SCOPE.md` §9.2; `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md` §M5;
`02_OWNERSHIP_AND_BORROW_CHECKER.md` §3–§4, §9–§10.

Review the exact staged diff in `reports/m5/M5.diff` (hash in `reports/m5/diff.sha256`),
excluding `reports/m5/M5.diff` and `reports/m5/diff.sha256` themselves.

Please independently verify:
1. The init lattice is a powerset union fixed point (not lossy maybe-init), with loop backedge convergence.
2. Move/read/drop transfer rules, E0401/E0402/E0403/E0409 precedence, reinitialization and immutable-binding behavior.
3. Drop-flag/insertion rules: one logical flag per `needs_drop` local (`DropFlag` descriptors), params initialized, reverse order, conditional vs definite drops, idempotence, StorageDead/overwrite handling, and the post-elaboration verifier.
4. Tests actually assert the gate: use-after-move, reinitialization, conditional initialization and exact destructor counts on straight-line, branch and loop paths.
5. No regression to M1–M4 or bridge; M5-only MIR operations cannot silently enter SSA.
6. Evidence freshness: run the gate or targeted checks from `reports/m5/M5_IMPLEMENTATION.md`; do not trust implementer claims.
7. Round-1 findings M5-01 through M5-14 are fixed in `reports/m5/FIXES_ROUND_1.md`; round-2 findings M5-15 through M5-19 are fixed in `reports/m5/FIXES_ROUND_2.md`; round-3 findings M5-15 through M5-18 residuals are fixed in `reports/m5/FIXES_ROUND_3.md`; round-4 finding M5-20 is fixed in `reports/m5/FIXES_ROUND_4.md`; verify each correction and rejection path.

Do not edit the repository. Return exactly one verdict with severity/file:line/spec/evidence/correction/acceptance for each finding.

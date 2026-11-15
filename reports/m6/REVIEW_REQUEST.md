# M6 independent review request

Milestone: M6 — borrow checker and non-lexical lifetimes.
Owner authorization: user message m01202 (start M6 only).
Base commit: `e7b860d776a4` (M5 accepted `5b51fd72436e`).

## Inputs for inspection

- Exact diff: `reports/m6/M6.diff` (only tracked/staged changes; excludes itself).
- Diff digest: `reports/m6/diff.sha256`.
- Round-12 fixes: `reports/m6/FIXES_ROUND_9.md`, `REVIEW_ROUND_11.md`, `REVIEW_ROUND_12.md`.
- Evidence: `reports/m6/M6_IMPLEMENTATION.md`, `reports/m6/checks.tsv`,
  `reports/m6/test_counts.tsv`, `reports/m6/run_checks.out`, `reports/m6/logs/`.
- Normative: `SCOPE.md` §9.2 (M6), `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md`
  §5–§7 and §10, `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` M6 gate, language/type/MIR/diagnostic specs.

## Required independent checks

1. Diff identity: `M6.diff` equals the staged tree (excluding itself and its digest); verify the
   recorded SHA-256.
2. Loan model and fixed point: shared/mutable provenance, branch and loop joins, ancestry,
   reborrow child suspension/resume, parameter/static inheritance.
3. NLL: last-use termination, terminator uses, storage/drop not uses, no stale active loans.
4. Place overlap: fields, constant indices, dynamic indices, derefs, distinct roots.
5. Conflicts and diagnostics: E0402/E0404/E0405/E0406/E0407, mutability and read/write/move/drop cases,
   return contracts; duplicate diagnostics not masking distinct defects.
6. Slice coercion and fat carriers; bounds-check MIR validation and SSA rejection.
7. Driver/ownership/SSA integration and that existing M1–M5 behavior/contracts remain green.
8. Evidence freshness and completeness: 9 configurations, 16 ctest tests, 87 borrow test definitions (86 dispatched plus one shared helper),
   full gate; report any claim not backed by logs.

## Constraints

- Read-only review: do not modify or stage repository files. The implementer is the only writer.
- Do not waive scope or spec obligations. Ordinary defects are not owner blockers.
- Return exactly one verdict: `PASS`, `NEEDS_CHANGES`, or `OWNER_BLOCKER`; each finding needs
  severity, `file:line`, spec reference, evidence, correction and acceptance check.

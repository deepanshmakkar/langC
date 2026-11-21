# M8 review request

Milestone: M8 — typed SSA and verifier.
Base commit: `36e4df34f662`.
Reviewed artifact: staged worktree diff excluding `reports/m8/M8.diff` and
`reports/m8/diff.sha256`; exact sha256 is in `reports/m8/diff.sha256`.

Required independent checks:
- verify diff identity and evidence freshness;
- build and run `langc_ssa_ir_tests` plus ctest;
- inspect all opcode families, guard/trap dominance, bounds-proof dominance, fat-reference
  construction/load/store/merge, loops/critical/irreducible CFG, phi placement/destruction,
  and injected-invalid verifier states;
- check that claims in `M8_IMPLEMENTATION.md` match the tree and that the synthetic-boundary
  limitation is not presented as source-complete.

Expected gate: `reports/m8/run_checks.sh`, `checks.tsv`, `test_counts.tsv`, `logs/`.


## Owner amendment (2026-11-18)

Owner approved the complete typed-SSA engine/verifier at the IR/model boundary. Source
frontend expansion is not required or authorized. The existing source-to-SSA pipeline is
wired to the project-owned typed verifier for every accepted source construct; synthetic
IR fixtures cover unexpressible families. Scope is recorded in `SCOPE.md` §12 and
`PROJECT_LEDGER.md`; deferred integration is in `reports/m8/TRACEABILITY.md`.

Review round 1 findings were fixed (operand/range checks, checked/aggregate/indirect
forms, bounds proof binding, fat descriptor/pairing, cast/address/memory shapes, CFG/
dominance-frontier/liveness/phi-edge repair, guard producer and division-overflow trap).
Verify the exact staged diff and the source-pipeline adapter, not only the synthetic
fixtures.

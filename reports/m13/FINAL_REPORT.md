# M13 acceptance report

- Milestone: M13 — scheduling, liveness, linear scan, spill/frame lowering and owner-authorized bounded source-level expansion.
- Base: `7557cd28facf78419d3fc7b68d15ee40ead56c76`.
- Owner authorization: `m08061`; scope amendment in `SCOPE.md` §3/§12, D11/D13 in `research/DECISION_LOG.md`.
- Verdict: independent PASS, 0 critical/major/minor findings (`reports/m13/reviewer-round2.txt`, SHA256 `fdcd1b4cf141550e724b096a8214e9f097a96956dee8bdad6592d86f8b070630`; round 3 re-PASS after post-commit N4 fix: `reports/m13/reviewer-round3.txt`, SHA256 `22d0cef6c4dcc86e7d269f2c7f7bff44d97a2086d84b0e4d59d51cedea7ccaa4`).
- Reviewer: fresh read-only `opencode-go/beam-free` xhigh run `del_mx2ux0af_rp3v`.

## Implementation

- Dependency-aware local scheduler with memory-base dependencies, schedule DAG text and `--no-sched` path.
- Instruction-position liveness, live intervals, call crossing tracking and linear scan over fixed GPR/XMM units with width-aware spills and interference verification.
- Layout-aware frame lowering: spill slots, saved registers, outgoing argument area, stack alignment and physical GPR/XMM registers.
- Bounded source extension: integer widths, F32/F64 literals and arithmetic/comparisons/casts, `extern "C"` declarations/blocks, unsafe FFI calls and bundled core/math modules through frontend/sema/MIR/SSA/typed IR/driver.
- Canonical driver fixtures in `tests/m13/source_and_backend_test.sh`, scheduler/allocator unit tests and negative diagnostics.

## Automated evidence

| Check | Result | Artifact |
|---|---|---|
| Debug CTest | 30/30 | `reports/m13/gate-debug-ctest.log` |
| Release CTest | 30/30 | `reports/m13/gate-release-ctest.log` |
| ASan CTest | 30/30 | `reports/m13/gate-asan-ctest.log` |
| UBSan CTest | 30/30 | `reports/m13/gate-ubsan-ctest.log` |
| ASan+UBSan CTest | 30/30 | `reports/m13/gate-asan-ubsan-ctest.log` |
| GCC CTest | 30/30 | `reports/m13/gate-gcc-ctest.log` |
| Source/backend fixtures | 26 checks, 0 failures | `reports/m13/source-and-backend.log` |
| Mutation checks | 5 seeded defects all detected; restored tree regreen | `reports/m13/mutations.log`, `reports/m13/postmutation-ctest.log` |
| Post-review Debug CTest | 30/30 | `reports/m13/postreview-ctest.log` |
| Post-commit fresh Debug | 30/30 | `reports/m13/postcommit/ctest.log` (initial, exposed N4), `reports/m13/postcommit/ctest-fix.log` (30/30) |
| Final six-config CTest after N4 | 30/30 each | `reports/m13/gate-{debug,release,asan,ubsan,asan-ubsan,gcc}-ctest-final.log` |
| Clean post-commit Debug | 30/30 | `reports/m13/postcommit/final/{configure,build,ctest}.log` |

## Review integrity

- Frozen tracked diff: `reports/m13/reviewer-round2.diff` SHA256 `23b8690fbcae4a41fed5439ac3626cdcac58cb500b15fd288f538017730156db`.
- Frozen status: `reports/m13/reviewer-round2.status` SHA256 `bf556881822c8e155101eb8bd9c890236031aaa4871414db15bf14ca0f7bd115`.
- Live tree matched both artifacts byte-for-byte before the verdict (`TREE_MATCHES_REVIEW_PACKET`).
- `git diff --check` clean.
- Round 1 findings and cumulative status: `reports/m13/FINDINGS.md`; all findings independently closed in round 2.
- - Round 2 PASS covered the original reviewed tree. A fresh post-commit build then exposed M13-N4 (`langc_runtime_abi_tests` assumed `.tmp/` existed); it was root-caused and fixed, and all six configurations were reconfigured/rebuilt with 30/30 CTest. Round 3 fresh independent review returned PASS with zero findings, closing N4.

Post-commit verification is recorded in `reports/m13/postcommit/` and `reports/m13/postcommit/final/`. Commits: implementation/acceptance `f58bd8cefe96a11ce142b8dd15eea0391caba433`, N4 fix/re-review `6882a6d4a33da68848bf8e1ecf7930b06fa3acaa`.

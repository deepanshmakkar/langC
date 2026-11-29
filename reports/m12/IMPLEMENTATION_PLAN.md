# M12 implementation plan

Base: `84dbee0c96232e649c6553a45c551357d9fe568d`.
Authority: `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:88-92`; supporting specifications `01`, `03`, `04`, `05`, `07`, and normative fixture manifest `10`. No specification or `SCOPE.md` changes.

## Delivery order

1. Implement and test the exact C++20 `extern "C"` runtime allocation, output, file, and panic ABI.
2. [DEFERRED `m07085`] Bundled `core`, `alloc`, `io`, `fmt`, and `math` module resolution and source implementations. Do not implement as M12.
3. Implement SSE2 lowering/conversions/comparisons at the machine/typed IR level and retain the §3 source restriction. Do not add floating-point source support.
4. Add explicit scalar/aggregate/fat-reference call and return lowering, stack arguments, PIE/PLT; keep unsupported source-level C ABI forms explicitly rejected under §3.
5. Add executable in-scope ABI/harness fixtures using typed IR/C/asm without expanding the source subset. Deferred source-level canonical fixtures must not be represented as implemented.
6. Run cumulative quality gates in all supported configurations, audit the whole M12 diff, then perform fresh independent review cycles until PASS. Only after PASS: verify exact tree, commit, and run post-commit checks.

M13 scheduling/liveness/allocation/spills and M14 graph coloring/hardening remain deferred. The M11 conservative stack-home backend is the starting point; call correctness must account for caller-saved and callee-saved state without claiming the later allocator milestones.

## Cumulative finding register and scope reconciliation

Owner decision `m07085` (2026-11-29) explicitly defers floating-point source support,
non-i32 integer-width source support, `extern "C"`, `unsafe`, bundled modules and their
canonical language-side fixtures from M12. These are future work with no new milestone
number. `SCOPE.md` §3 remains frozen. Existing backend/runtime implementation and
evidence are preserved; no remaining in-scope acceptance criterion or independent
review requirement is waived.

| ID | Source | Severity | Root cause / status | Remediation and acceptance | Automated | Independent |
|---|---|---|---|---|---|---|
| M12-001 | Pre-implementation audit | Deferred by owner | Source and bundled library surfaces remain MVP-limited; parser/sema only expose i32/bool/unit. Explicitly deferred `m07085`; do not implement as M12 work. | Record as future work without a milestone assignment. | N/A | N/A |
| M12-002 | Pre-implementation audit | Major | Native backend lacked SSE2, calls/returns, aggregates, sret, and stack arguments. Implemented and independently reviewed with 0 findings. | Added Machine IR forms/descriptors/verifier coverage and verified lowering; ABI fixtures in both directions. | PASS — `reports/m12/reviewer-final.txt` | PASS — 27/27 Debug and multi-config |
| M12-003 | Pre-implementation audit | Major | Runtime previously exposed only trap and integer helpers; exact C ABI plus allocation/output/file/panic implemented and independently reviewed with 0 findings. | Implemented exact C ABI and allocation/File/panic ownership tests. | PASS — `reports/m12/reviewer-final.txt` | PASS — 27/27 Debug and multi-config |
| M12-004 | Pre-implementation audit | Deferred by owner | Bundled modules reject imports as pre-M12. Explicitly deferred `m07085`; do not implement as M12 work. | Record as future work without a milestone assignment. | N/A | N/A |
| M12-005 | Pre-implementation audit | Deferred in part by owner | Canonical 35-fixture manifest includes source-level fixtures explicitly deferred `m07085`; in-scope IR/C harness evidence was independently verified. | Preserved harness evidence and independently checked that no deferred source-level fixture was claimed as passed. | PASS — in-scope only | PASS — `reports/m12/reviewer-final.txt` |

A read-only dependency investigation was dispatched as `del_mx0gzlgb_dp3f`; its result will refine this plan without changing scope.

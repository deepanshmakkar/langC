# M13 implementation plan

Owner authorization: `m08061`. Base commit: `7557cd28facf78419d3fc7b68d15ee40ead56c76`. Scope authority: `SCOPE.md` §3 “M13 owner-approved source-level extension”, §12, `research/DECISION_LOG.md` D13, `PROJECT_LEDGER.md` D13.

Normative M13 gate: `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:94-98`. Supporting specs: 01 language, 03 IR, 04 x86-64 backend, 05/10 ABI, 06 CLI, 07 runtime.

## Authorized scope

Retain the normative M13 gate: dependency-aware local scheduler, machine liveness/live intervals, linear scan, fixed-register constraints, spill slots and frame lowering. Gate evidence: scheduler dependency suite, schedule on/off agreement, high-pressure/call/loop fixtures, ABI and stack-alignment suite.

Add the bounded source-level extension recorded in `SCOPE.md`: integer widths/floats, literals/operators/casts, `extern "C"` declarations/exports with scalar FFI, `unsafe` blocks authorizing only FFI calls, bundled module imports, and canonical fixtures compiled through the real driver. Excluded: M14+ features, raw-pointer source operations, structs/enums/traits/generics/closures/loops/match, arrays/slices/strings, non-bundled module roots, and normative spec changes.

## Dependency-ordered work

1. **Authority and evidence skeleton** — SCOPE/DECISION_LOG/LEDGER amendment; this plan; cumulative finding register; report directories. No implementation may claim acceptance before review.
2. **Frontend** — extend `TokenKind`, lexer literal classification and token rendering; extend `frontend::Type`/`Expr`/`Function` AST with scalar widths, float/int literals, casts, unsafe blocks, extern declarations/exports and module path fields; extend parser precedence and diagnostics. Reject C ABI types outside the authorized subset with explicit diagnostics.
3. **Semantics/HIR/MIR/typed SSA** — map scalar types and literals, width/range checks, checked/unchecked operation rules, casts, call safety (`E0410` outside unsafe), extern symbol linkage and raw-pointer validation. Preserve typed SSA verifier/provenance invariants; add forms only where existing IR cannot represent an operation.
4. **Backend/ABI/runtime** — reuse M11/M12 descriptors, Machine IR and emitter. Extend lowering for narrow/wide integers, floats, casts, C calls, exported symbols and unsafe scalar pointer operations; keep private ABI contracts intact.
5. **Scheduler and allocator** — add machine CFG/dependencies, liveness and live intervals, deterministic local scheduler, linear scan with fixed-register constraints, spill slots and frame lowering. Schedule on/off must produce semantically identical executable results. Retain the existing verified path as the control.
6. **Bundled modules and driver** — replace pre-M13 import rejection for authorized bundled paths; wire module loading, symbol resolution and runtime/library declarations through the compiler driver; emit deterministic diagnostics for missing/private/invalid imports.
7. **Tests and gates** — canonical `.lang` fixtures for every source capability, negative diagnostics, cross-feature fixtures, schedule on/off differential, high-pressure/call/loop, ABI/stack alignment, runtime ABI and both LLVM/native paths. Retain build-configuration and mutation evidence; claims must be machine-generated.
8. **Audit and review** — cumulative pre-review audit, exact frozen diff/hash, review packet, fresh Beam Free read-only review, consolidated remediation loop until PASS, then ledger/acceptance records/commit/post-commit checks.

## Reuse vs new work

Reuse: M12 scalar/SSE2 and C/private ABI lowering, runtime C ABI, Machine IR descriptors/verifier, x86-64 emitter, typed SSA/provenance, existing package/module loader skeleton, CTest/CMake multi-config infrastructure.

New: source scalar type/literal/cast/safety representation, extern/unsafe AST and sema, bundled module compiler integration, scheduler/liveness/intervals/linear scan/spill/frame pass, source-path fixtures for the authorized extension.

## Acceptance checks to run

- Full Debug, Release, ASan, UBSan, ASan+UBSan and GCC CTest configurations.
- Native/no-LLVM and LLVM-ir CLI gates; ABI and stack-alignment suite; focused new source fixtures; negative diagnostics.
- Schedule on/off differential over the same corpus; high-pressure/call/loop fixtures; runtime differential where appropriate.
- Mutation checks for new passes and source rules; no mutation may pass all assertions.
- `git diff --check`; exact reviewed diff/status hashes; tree comparison after review.

## Current status (2026-11-30)

Implementation and all local gates are green: Debug/Release/ASan/UBSan/ASan+UBSan/GCC CTest 30/30, source/backend fixture 26/26, mutation checks fail all seeded defects and the restored tree regreens. Fresh independent reviewer `del_mx2ux0af_rp3v` returned PASS with zero findings (`reports/m13/reviewer-round2.txt`); post-review Debug CTest is 30/30 (`reports/m13/postreview-ctest.log`). M13 is accepted subject to this commit and post-commit verification.

## Known limits at plan time

No implementation or evidence exists yet at base commit. The read-only architecture map is a supporting input, not an acceptance artifact. Any feature outside the exact §3 amendment is out of M13 scope and must not be claimed.

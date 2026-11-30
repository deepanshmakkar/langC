# M14 dependency-ordered implementation plan

Owner: `m12851` (D14, B04 resolved). Base: `9c6ca12c11122261f3cd34b8d866dc5d7bef4618` (M13 accepted state). M13 source subset is frozen; M14 is backend-only unless a normative clause requires otherwise. No M15+ capability is authorized.

## Current status (2026-11-30)

Implementation and six-config local gates are complete. Independent Beam PASS is pending; no M14 commit has been made. See `reports/m14/FINDINGS.md` and `reports/m14/METRICS.md`.

## Normative scope

- Gate: `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:100-104`.
- Allocator/layout/verifier: `spec/compiler_toolchain_spec_v2_1/04_X86_64_BACKEND_SPEC.md` §3, §4.1, §6.1-§6.3, §7.1, §12.
- Retain M13 behaviour: linear scan default and all M13 gates remain green.
- Approved by M14 definition: interference graph, coalescing, simplify/freeze/spill selection, iterative spill rewrite, deterministic block layout/fall-through/branch simplification, post-allocation machine verification, both allocators for comparison, and spill/move/frame/code-size/compile-time/runtime metrics.
- Needs separate owner decision (not taken): new source constructs or semantics; CLI surface expansion such as `--allocator=`; M15 dumps/profiling. Select the allocator internally via `LANGC_RA` with default `linear` for tests only.

## Dependency order

1. **Freeze interfaces (no behaviour change).** Extend `include/langc/backend/regalloc.h` with `AllocatorKind`, `AllocationMetrics`, `allocateGraphColoring`, and additive `LivenessResult` live-in/live-out sets. Add `Layout::spills`/`moves`/`allocator` fields. Add `include/langc/backend/layout.h`. Wire new sources in `CMakeLists.txt`.
2. **Enrich liveness.** `src/backend/regalloc.cpp::computeLiveness` already does backward live-set dataflow; expose live-in/live-out sets in addition to intervals. Keep M13 interval API and results unchanged.
3. **Graph-coloring allocator.** New `src/backend/graph_coloring.cpp`: build interference from live sets and register-unit aliasing/classes; add move preferences from `Copy`/`Mov`; simplify/freeze with conservative Briggs/George-style coalescing; weighted spill selection (uses/defs, loop depth proxy, live-range length, reload cost); iterative spill rewrite with bounded fixpoint; assign colors; insert/remove physical moves; populate `Layout`. Do not coalesce across fat bundles.
4. **Post-RA verification hardening.** Extend `verifyAllocation` to check allocator-independent correctness: interference, fixed/tied/early-clobber constraints, call clobbers, spill bounds/alignment, callee-save preservation, frame alignment and frame-index elimination. Keep M13 verifier behaviour for linear scan.
5. **Deterministic layout.** New `src/backend/layout.cpp`: entry first; deterministic reverse-postorder with stable block-ID tie-breaks; loop-header-before-body where CFG admits; fall-through choice; complete §4.1 predicate inversion; omit jump-to-next; no branch threading or block merging.
6. **Driver wiring.** `src/driver/main.cpp`: select/schedule/allocate/verify/layout/post-RA verify; `LANGC_RA=graph` selects graph coloring without CLI changes; dump allocation metrics with `LANGC_DUMP_BACKEND=allocation|all`.
7. **Emitter.** `src/backend/x86_64.cpp`: emit blocks in laid-out order and omit redundant jump-to-next/inverted branch forms. Preserve M13-N2 physical parameter moves, M13-N3 saved-register frame area, outgoing area and stack alignment.
8. **Tests.** Add `tests/unit/m14_backend_test.cpp` (interference/coalescing/spill, both allocators on the same fixture) and `tests/m14/native_compare.sh` (linear vs graph on the frozen M13 corpus, status equivalence, metrics). Register in CMake; do not modify M13 tests.
9. **Evidence/review.** Run Debug/Release/ASan/UBSan/ASan+UBSan/GCC CTest; mutation checks; `git diff --check`; `reports/m14/METRICS.md`; freeze diff/status; fresh D14 Beam reviewer (`opencode-go/beam-free`, strongest supported reasoning, read-only).

## Risks inherited from M13

- Saved-register homes must remain below the 48-byte push area.
- GPR/XMM parameters need physical moves into allocated units.
- Scheduler memory-base dependencies and barriers must remain.
- XMM live across calls must spill; callee-saved GPRs may stay allocated.
- Fat-bundle component identity must survive allocation/spills.
- Frame size, outgoing area and alignment remain authoritative.
- Default allocator remains linear scan.

## Current status (2026-11-30)

Implementation and local evidence are complete. Six configurations pass 32/32; reviewer round-1 findings F1-F3 are fixed with targeted and full regressions; mutation checks detect terminator-liveness removal, forward-layout substitution, disabled allocator selection, and CFI removal. Fresh D14 Beam reviewer `del_mx36zldl_vyg6` returned PASS with 0 findings; post-review Debug CTest passed 32/32. The reviewed tree is ready for stage and commit.

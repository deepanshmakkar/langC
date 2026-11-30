# M14 cumulative finding register

Base: `9c6ca12c11122261f3cd34b8d866dc5d7bef4618`. Owner: `m12851` (D14).
Status values: OPEN / FIXED / AUTOMATED_VERIFIED / INDEPENDENTLY_CLOSED / DISPUTED_WITH_EVIDENCE.
Local automated checks are not independent acceptance.

## Planner audit

| ID | Finding | Root cause / correction | Acceptance | Status |
|---|---|---|---|---|
| M14-P1 | Interference graph must use precise live sets, not coarse block ranges. | `computeLiveness` now exposes `live_after` at every instruction; graph edges and post-RA verifier use those sets. | `langc_m14_backend`, pressure native probe, six-config CTest. | INDEPENDENTLY_CLOSED |
| M14-P2 | Linear-scan intervals unsound for loop-backedges. | Backward pass calls `rangeUse` for every live value before erasing defs/adding operands; intervals cover loop-carried uses. | M13 loop test restored; six-config CTest. | INDEPENDENTLY_CLOSED |
| M14-P3 | Coalescing must not merge interfering or mixed-class/bundle values. | Coalesce only move pairs with same class/bundle, no interference, union-find degree check; group consistency enforced. | `copyChain` unit assertion, six-config CTest. | INDEPENDENTLY_CLOSED |
| M14-P4 | Memory operands hidden vreg bases broke scheduling/liveness. | Scheduler and liveness count `Operand::Kind::Memory.base` as uses. | `langc_m11_native`, `langc_m13_backend`, `langc_m14_backend`. | INDEPENDENTLY_CLOSED |
| M14-P5 | Layout must retain block IDs for machine verifier/CFG. | `layout.cpp` computes reverse postorder with stable BlockId tie-break; IDs and CFG stay stable; emitter consumes `block_order`. | `branches()`/diamond/loop/irreducible unit assertions, native fixtures. | INDEPENDENTLY_CLOSED |
| M14-P6 | Fall-through and predicate inversion must be correct. | Emitter selects no jump for target==next, inverted `jcc` for true==next, both jumps otherwise; `invertCond` covers all `Cond`. | Assembly assertions in `langc_m14_backend`, native compare. | INDEPENDENTLY_CLOSED |
| M14-P7 | Callee-saved values need valid CFI and frame offsets. | Prologue/epilogue emit `.cfi_*`, per-unit DWARF numbers and offsets; saved homes remain below 48-byte push area. | `.cfi_startproc`/`.cfi_endproc` assertions, six-config CTest, mutation. | INDEPENDENTLY_CLOSED |
| M14-P8 | Both allocators must remain selectable and linear-scan default. | `LANGC_RA=graph` selects graph coloring; no CLI change; native compare checks allocator reports. | `langc_m14_native_compare`. | INDEPENDENTLY_CLOSED |
| M14-P9 | Need spill/move/frame/code-size comparison evidence. | `reports/m14/METRICS.md` records counts and sizes from both allocators and both scheduling modes. | Native compare log. | INDEPENDENTLY_CLOSED |

## Implementer audit

| ID | Finding | Root cause / correction | Acceptance | Status |
|---|---|---|---|---|
| M14-N1 | Initial graph interference used whole-block live sets and intervals, yielding 46 spills and unsound grouping. | Use instruction-position live-after sets for graph edges and verifier; keep intervals for linear scan and weighted cost. | Pressure fixture and unit test. | INDEPENDENTLY_CLOSED |
| M14-N2 | Initial allocator-kind check was absent and Layout had no block order. | Add `AllocatorKind`, `Layout::allocator`, `block_order`, verifier kind check. | Unit/native tests. | INDEPENDENTLY_CLOSED |
| M14-N3 | M14 unit fixture first joined branch values without a phi, producing an invalid SSA def/use dominated from one side. | Branch blocks return own values; layout assertions independent of SSA merges. | `langc_m14_backend`. | INDEPENDENTLY_CLOSED |
| M14-N4 | Branch layout assertion assumed linear scan sets `block_order`; it does not need to. | Unit test calls `layoutBlocks` before comparing both allocators' deterministic order. | `langc_m14_backend`. | INDEPENDENTLY_CLOSED |
| M14-N5 | Native compare recorded `$?` after assignments, reporting successful runs as rc=0. | Capture `run_status` immediately after execution; remove placeholder grep. | `langc_m14_native_compare`. | INDEPENDENTLY_CLOSED |
| M14-N6 | CFI offsets initially used saved-unit index rather than number of pushed registers. | Track cumulative `pushed` count in prologue and `remaining` in epilogue. | Assembly assertions and linker/executable tests. | INDEPENDENTLY_CLOSED |
| M14-F1 | CRITICAL: terminator value was omitted from instruction-level liveness, so a value defined before a call and returned after it could be clobbered. | Seed `live` with Return/Branch `terminator.value` before the backward walk; `callReturn()` unit fixture asserts live-across-call and both allocators are verified. | `langc_m14_backend`, `langc_m14_native_compare` `call_return.lang` fixture, ASan/UBSan gates. | INDEPENDENTLY_CLOSED |
| M14-F2 | MAJOR: DFS preorder was not stable reverse postorder and had no loop/irreducible coverage. | Iterative DFS postorder reversed with stable BlockId tie-break; unit fixtures cover diamond, loop and irreducible CFGs plus repeated deterministic layout. | `langc_m14_backend`, reverse-sort mutation. | INDEPENDENTLY_CLOSED |
| M14-F3 | MINOR: linear spill metric was boolean. | Count nonnegative `Layout::slot` entries and publish the count in metrics/native dump. | `langc_m14_backend` equality assertion, native compare metric logs. | INDEPENDENTLY_CLOSED |

## Mutation checks

`reports/m14/mutations-round2.log`: terminator liveness removal, forward-layout mutation, disabled allocator selection, and CFI removal were each detected by targeted CTest (all rc=8). Mutated sources were restored, rebuilt, and full Debug CTest passed (`reports/m14/postmutation-ctest.log`, 32/32, 55.08s).

## Independent review

Round-1 reviewer: NEEDS_CHANGES, CRITICAL 1 / MAJOR 1 / MINOR 1 (`reports/m14/reviewer-round1.txt`). All findings were fixed and affected checks rerun. Fresh D14 reviewer `del_mx36zldl_vyg6` returned PASS with CRITICAL 0 / MAJOR 0 / MINOR 0, FINDINGS NONE (`reports/m14/reviewer-round2.txt`); all in-scope findings are independently closed.

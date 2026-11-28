# M10b traceability: IR capabilities and remaining gaps

Baseline for this table: `reports/m10/TRACEABILITY.md` (written when M10b was deferred). M10b is
implemented on top of `578c1ae` under the approved design (`reports/m10b/PROPOSAL.md` revision 10).

## Capabilities the amendment adds

| Capability | Where | Consumer |
| --- | --- | --- |
| stack slots (`SsaSlot`) with byte size, alignment, scalar element or aggregate | `include/langc/ssa/ssa.h` | verifier V2/V4/V6/V11, `sroa`, `slot-promote`, `load-licm` |
| aggregate layouts (`SsaAggregate`, `SsaField`) with canonical layout | same | verifier V10, `sroa`, typed projection (`FieldAddr`) |
| `Alloca` (entry block, one per slot, zero-initialized) | same + V2/V4 | promotion, inlining refusal |
| `Load` / `Store` with slot, address, offset, width | same + V4/V5/V6/V7/V8/V11 | `store-forward`, `load-cse`, `dse`, `load-licm`, each querying the alias analysis `aliasOf` directly (no `alias` stage exists) |
| value classes (`Scalar`, `Address`) | same + V1/V9 | every pass that renumbers values |
| effect declarations (`SsaEffect`, `call_effects`, `effectsFor`) | same + V1 | DCE may-trap roots and the LICM/store-forward/load-CSE barriers; SCCP does not use effects (loads and allocas are Overdefined there) |
| typed projection of memory IR | `src/ssa/typed.cpp` | M8 provenance/extent verification |
| LLVM emission of slots and memory accesses | `src/llvm/llvm_ir.cpp` | the `clang++ -O0` backend step |

## Gaps that remain (not in M10b scope)

1. **No source-language memory syntax.** The language cannot declare arrays, structs or references
   yet, so no corpus program exercises slots. All memory-pass evidence is IR-level, and per-level
   byte equality (48/48) shows the amendment is inert for existing sources. Closing this requires a
   source-language decision (out of scope; no unapproved features).
2. **No arrays or object extents.** Aggregates are homogeneous-field structs with canonical layout;
   there is no array type, no dynamic indexing and therefore no bounds/extent metadata for memory
   accesses. M8's extent rules apply to typed `FatRef` values, not to slots.
3. **No alias metadata or points-to sets.** Alias analysis is slot-identity based
   (`MustAlias` for identical accesses, `MayAlias` for other same-slot overlaps, `NoAlias` for
   distinct slots and for disjoint ranges of one slot). Anything beyond that would need allocation
   sites, and interprocedural information does not exist because addresses cannot escape.
4. **No memory SSA / cross-block memory optimization.** Store forwarding, load CSE and DSE are
   same-block only; there is no available-expression or store-liveness dataflow across blocks.
5. **ADCE is the M10a control-dependence implementation** (owner-accepted deviation): dead diamonds
   with pure, phi-free arms. Full control-dependence ADCE over memory effects is not implemented.
6. **No non-terminating callee inlining, no recursion inlining, no profile data.**
7. **Trapping arithmetic is never hoisted or folded when it can trap** — intentional, unchanged from
   M10a; M10b adds no new speculative execution.
8. **M11 (machine IR + x86-64 backend) does not exist.** Slot emission currently goes through LLVM IR
   at `clang++ -O0`; the optimizer's IR-level results therefore cannot be translated into a runtime
   claim.
9. **Randomized memory coverage is structural, not semantic.** `testRandomizedMemoryInvariants`
   emits no calls (so the memory-writing-call barriers of store-forward, load-CSE, DSE and
   load-licm are covered only by named fixtures), never executes the IR, and its `load-licm` case
   is one fixed canonical loop rather than a generated one. It asserts structural invariants
   (verifier per stage, slot-id validity) and that the access counts still drop across the
   pipeline — the drop counters prove the pipeline keeps rewriting memory, not that each pass
   fires — and it is not a differential test. Round 10 added the barrier fixtures and measured the detection limit: with
   one memory pass disabled, only `slot-promote` and `load-licm` make the randomized test fail.
   See `M10B_IMPLEMENTATION.md` §5.

## Traceability of the M10 checklist

| Spec item | M10a | M10b |
| --- | --- | --- |
| stack-slot promotion | — | `m10b.promote.1` (O1) |
| SROA | — | `m10b.sroa.1` (O2) |
| conservative alias analysis | — | `aliasOf` (analysis query consumed by the four memory passes), `m10b.alias.1` |
| ADCE | `m10.adce.1` (accepted deviation) | unchanged |
| loop canonicalization | `m10.loop.1` | unchanged |
| LICM | `m10.licm.1` (pure non-trapping ops) | `m10b.licm.2` (loads) |
| induction-variable simplification | `m10.iv.1` | unchanged |
| budgeted inlining | `m10.inline.1` | refuses slot-bearing callees |
| load CSE / store forwarding / DSE | — | `m10b.lcse.1`, `m10b.sf.1`, `m10b.dse.1` |

M10 is complete only when both M10a (accepted, commit `578c1ae`) and M10b (this work, pending its own
independent PASS and commit) are accepted.

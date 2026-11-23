# M10b traceability: missing IR capabilities (deferred)

M10b (stack-slot promotion, SROA, conservative alias analysis, memory optimizations) is deferred
by owner decision. This file records exactly what the current IR cannot express, so the future
IR-substrate expansion can be scoped and traced against the normative plan.

## Capability gaps in the optimized IR (`include/langc/ssa/ssa.h`)

| Capability | Current state | Needed for | Normative reference |
| --- | --- | --- | --- |
| Stack slots / `alloca` | none; locals are pure SSA values, `stack.addr` exists only in the typed verification IR, which is not lowered | stack-slot promotion, SROA | `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md` (memory/optimizer section), SCOPE.md §9.2 M10 |
| Loads / stores | none; `SsaInst::Kind` is `{ConstInt, ConstBool, Unary, Binary, Call, Cast}` | ADCE over memory, DSE, store-to-load forwarding | same |
| Aggregate values in the optimized IR | none; aggregates exist in `typed_ir.h` only | SROA, aggregate scalar replacement | same |
| Address/alias metadata | none; no address-taken values, no alias classes, no provenance on the optimized IR | conservative alias analysis | same |
| Array/object extents | none; extents live only in the typed verifier (`GlobalSymbol::size`, stack object layout) | bounds-based promotions, dependence analysis | `03_IR_AND_OPTIMIZATION_SPEC.md` extent rules used by M8 |
| Function/loop metadata for memory | loop analysis is scalar-only (induction variables over values, not addresses) | LICM of loads/stores, loop versioning | same |

## What M10a therefore does not claim

- No memory optimization, no alias reasoning, no stack promotion: the passes only transform scalar
  values, control flow and calls.
- The typed IR (M8 verifier) is *not* the optimization substrate (D01/D04); it remains the
  verification model, so M10b also needs a lowering story for `fatref`/descriptor/provenance facts.
- Loop and inlining evidence is IR-level (unit fixtures). The source corpus has no loop syntax, so
  no source-level loop workload exists; this is correctness evidence, not performance evidence.

## Entry criteria for a future M10b authorization

1. Owner-approved IR-surface amendment adding slots/allocas, loads/stores and aggregate values.
2. Extent and provenance rules preserved from M8 (no silent promotion of unknown provenance).
3. Alias model stated explicitly with a conservative default.
4. Baseline re-measured from the then-current accepted commit, same environment and workloads.

# M8 implementation — typed SSA and verifier

Base: `36e4df34f662` (M7 accepted docs commit `36e4df3`, code `32a68b684dcf`).
Scope: SCOPE.md §9.2 M8; `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md`.

## Delivered

- `include/langc/ssa/typed_ir.h`: typed value/type tree, M8 opcode catalogue with
  effect and trap metadata, guards/bounds proofs, fat-reference carriers, phi bundles,
  blocks/terminators, function/program model, CFG analysis (predecessors, successors,
  reachability, dominators, dominance frontier, block liveness), critical-edge splitting,
  phi placement, value renaming and parallel-copy destruction.
- `src/ssa/typed.cpp`: verifier for the implemented type/opcode families, definitions,
  dominance, phi edges, terminator shape, switch/call/trap rules, guard-consumption
  dominance, bounds-proof dominance/matching, fat-descriptor initialization and same-block pairing,
  effect declarations and the checked operand/result contracts listed below. It is not a
  complete implementation of every future nominal/aggregate/borrow type family.
- `include/langc/ssa/provenance.h`, `src/ssa/provenance.cpp`: layout
  (`layoutOf`), allocation/global/symbolic provenance, access ranges, enum variant
  dataflow over the CFG with tag-guard refinement, proven tag-scan, and
  `verifyProvenance` integration. Coverage includes `is_enum` aggregate restriction,
  two-pass verification, enum payload proofs, copied/moved enums, aggregate
  parameter refinement, alias kills through unknown/symbolic writes, and
  field/element/offset disjointness for memcpy.
- `tests/unit/ssa_ir_test.cpp`: 19 test groups (negative families included) covering constants, integer/float/checked
  arithmetic, divisions/shifts, guards and traps, casts, pointers, aggregates, memory,
  bounds proof dominance, fat references and pair phis, calls/debug, CFG loops,
  irreducible CFG, critical-edge splitting, phi placement, phi destruction cycles,
  liveness and injected-invalid states.
- CMake target `langc_ssa_ir_tests`; ctest is 19 tests.

## Boundary and limitations

- The source frontend still accepts the pre-M8 scalar language. The driver now adapts
  every accepted source function into a typed projection and runs the project-owned
  `typed_ssa::verify`; source lowering continues to use the scalar SSA types consumed by
  the LLVM path. No typed opcode is reachable from an unverified source program.
- Synthetic typed-IR fixtures cover instruction families, CFG shapes, fat references and
  guards not expressible through the current frontend. The new
  `testEnumProvenanceAndAggregateAliasing` covers accepted payload proofs, external
  parameter refinement, same-block clobber, symbolic aliasing, sibling joins,
  disjoint field copies, unknown reinterpret offsets and non-enum `enum.make`.
  Full gate evidence: `reports/m8/checks.tsv`, `reports/m8/test_counts.tsv`,
  `reports/m8/logs/` (9 configurations, 19/19 ctest each, format/tidy clean).
- Code-review round 1 (`reports/m8/REVIEW_CODE_ROUND_1.md`) findings were fixed:
  dynamic-count writes now count as dirty in the tag scan and kill symbolic-root keys;
  narrow unsigned `ptr.offset.unsafe` deltas are zero-extended (`I32` stays signed);
  `enum.payload` requires one operand and an in-range variant. New fixtures cover a
  dynamic memset between tag read and guard, a symbolic enum pointer with a dynamic
  concrete write, a `u8 255` offset collision, a disjoint aggregate copy, an
  overlapping `memmove` and malformed payload variants.
- Code-review round 2 (`reports/m8/REVIEW_CODE_ROUND_2.md`) fixed a symbolic-key hole in
  the tag scan (unknown access through a different root now dirties a symbolic key),
  pinned an `i32 -1` scaled-offset collision, and documented the catalogue smoke test
  as shape/effect coverage only (per-family positives/negatives are separate). Round 3 added
  the concrete-unrelated-root positive control, a Unit `extractvalue` with `Effect::None`,
  qualified-tag, unit-only-enum and `aggregate.move` proofs, and documented the
  `global.addr` identity-token and narrow-offset tolerances as modeling limitations. Broader source-language integration
  is deferred and recorded in `reports/m8/TRACEABILITY.md`; M8 is not claimed at the
  source-language or v2.1 level.
- `memcpy`/`memmove` do not prove that fat-reference descriptors are never copied as
  bytes; the verifier models fat descriptors as logical carriers and tests exercise
  construct/load/store/merge, not physical 16-byte layout.
- `constructSsa` inserts dominance-frontier phis and rewrites uses for the current
  block-definition model; `renameValues` supplies versioned analysis definitions and
  `destroyPhi` implements parallel-copy destruction. Full source-variable/versioning
  integration remains deferred. This limitation is explicit.
- Review round-1 findings were addressed in the verifier: parameter/address operand range
  checks, aggregate/unit returns, checked negation results, indirect-call signatures,
  exact bounds-check/proof binding, proof dominance, fat descriptor initialization and
  paired phi components, pointer/integer and integer-width casts, field/element address
  shapes, memory-operation arity, canonical duplicate edges, standard dominance frontier,
  phi/liveness operand coverage, critical-edge phi repair, unreachable-definition
  dominance, guard producer requirement and division-overflow failure traps.

## Round-4 code-review fixes

- Descriptor slot state is a must-analysis over 16-byte provenance ranges (`verifyDescriptors` in `src/ssa/provenance.cpp`): `fatref.store` installs the carrier id at the destination key; a symbolic destination clears the whole map; other destinations kill overlapping slots. `aggregate.make`/`enum.make`/`insertvalue`/`memset`/`memcpy`/`memmove`/unknown calls kill slots by their access range, `aggregate.copy` copies definite slots from source to destination, `aggregate.move` transfers them, and joins intersect after normalizing missing entries to Unknown. Slots require 8-byte-aligned offsets.
- Descriptor-containing aggregates count as live descriptors: `containsFatRef` makes `memcpy`/`memmove`/`memset`/`aggregate.copy`/`aggregate.move` reject them.
- `call.indirect` is shape-checked at function level (callee function pointer, arity, argument/result types); full resolution remains in program verification.
- Enum transfer fixtures tag the source before `aggregate.copy`/`move` and read the payload on the destination; disabling transfer fails them.
- The old vacuous catalogue is retained as a smoke test; the enum provenance matrix now includes both-branch agreement, a second symbolic pointer, same-block make before payload, guard-block write invalidation, unreachable payloads, descriptor clobbering, and aliasing descriptor parameters.

# M8 round-18 fixes

Round 17 review: `reports/m8/REVIEW_CODE_ROUND_17.md`.

| Finding | Severity | Fix | Fixture / evidence |
|---|---|---|---|
| R17-1 unknown lost on a second same-kind merge | MAJOR | `src/ssa/typed.cpp` `assign`: same-kind merge keeps `unknown = true` when either contributor is unknown | `unknown_second_merge` (select of stack and merged-unknown, claimed length 2 over one element must accept); mutation disabling the merge branch now fails |
| R17-2 order-dependent ambiguity when unknown merges first | MAJOR | `assign`: Unknown + known adopts the known kind/id and keeps `unknown`, so a later differing known origin reaches the ambiguity rule | `unknown_then_two_stack_origins`; mutation removing adoption fails |
| R17-3 `verify` dereferences unchecked result pointee (SEGV) | MAJOR | early `require(inst.type->kind == Pointer && inst.type->pointee, "SSA element address malformed")` before any dereference; offset propagation guards the same shape | `element_addr_bad_type`; mutation removing the require SEGVs |
| R17-4 unknown mechanism double-guarded, only stack fixtured | MINOR | early-out covers both "no origin entry" and "merged unknown"; extent checks run only for known stack/global origins | `element_addr_no_origin_extent`, `unknown_global_extent`, `unknown_carrier_extent`; mutation removing the early-out fails |
| R17-5 global extent ignored static projection offsets | MAJOR | `Origin` tracks `offset`/`offset_known` through `field.addr`, `element.addr` and `ptr.offset.unsafe` constant deltas; global extents are computed from the remaining `symbol->size - offset`; a stack `element.addr` remains one element by the type rule (base pointee equals result pointee) | `global_field_offset`, `global_ptr_offset`; disabling the field step fails |
| R17-6 misleading message when the element is larger than the object | MINOR | distinct diagnostics: `SSA global object is too small for the element` (`offset + element.size > size`) and `SSA global size is not a multiple of the element size` (non-divisible remainder) | `global_too_small`, `global_size_not_multiple`; forcing or removing either require fails |

Mutation evidence: the seven checks above each turn `build/debug/langc_ssa_ir_tests` red (`rc != 0`); the restored tree passes.

Extent model (owner option 3) unchanged: compiler-owned stack objects and declared globals are extent-checked from object size; dynamic `slice.from.array`/`string.literal` extents remain trusted-lowering obligations, documented in `reports/m8/BLOCKER_DESIGN.md` §8 and `reports/m8/OWNER_DECISION_EXTENTS.md`.

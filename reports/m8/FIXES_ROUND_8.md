# M8 fixes — review round 8

- R8-01: descriptor slots require pointer-to-FatRef, same-slot store erases prior carrier state, memcpy/memmove/memset over FatRef slots reject. Per-slot layout/alignment and unknown-call invalidation remain partial.
- R8-02: `EnumPayload` requires its proof to dominate the use.
- R8-03: aggregate readers now take pointer-to-aggregate; aggregate/enum writers require pointer destinations, field counts/types and copy/move aggregate identity; unit-payload result rule remains partial.
- R8-04: descriptor join ignores predecessors outside the block's reachability component.
- R8-05: unreachable dominance is cycle-safe (visiting memo returns true), fixing sole-entry dead cycles while retaining bypass rejection.
- R8-06: `Variable` accepts explicit per-block definition values and fallback skips non-producing instructions; full edge-specific renaming/`renameValues` remains incomplete.
- R8-07: `sret` required exactly for aggregate/FatRef results, forbidden for scalars, pointee must match result; environment type/calling convention remains partial.
- R8-09: review files saved; ledger M8 still in progress.
- R8-08: positive coverage for the normative families remains incomplete.

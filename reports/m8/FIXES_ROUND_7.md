# M8 fixes — review round 7

- R7-01: descriptor state computed by an order-independent fixed point over all predecessors; higher-id join predecessors are no longer skipped.
- R7-02: slot state now encodes `(slot value, carrier id)`; wrong-carrier and cross-slot loads reject. Slot layout/alignment, memcpy/memset live-descriptor prohibition, and copy-transfer mode remain partial.
- R7-03: signed division/remainder guards accept `DivisionByZero` or `DivisionOverflow`; `fromSsa` emits `DivisionOverflow` for constant `MIN/-1`, `DivisionByZero` otherwise.
- R7-04: `FieldAddr` requires aggregate exact field; `ExtractValue`/`EnumTag` require aggregate and exact field/type; `EnumPayload` requires a matching variant proof token; `AggregateMake` checks field count/types. Enum tag/payload agreement and overlapping aggregate copies remain partial.
- R7-05: unreachable dominance uses recursive all-predecessor dominance, not path reachability.
- R7-06: guarded-value checks now include unreachable blocks; success-edge dominance is enforced.
- R7-08: call `sret` must be a pointer to an aggregate; environment values must be in range. Calling-convention/parameter mapping remains partial.
- R7-09/R7-07: tests and full construction/renaming remain incomplete; `constructSsa` still uses the last block result and `renameValues` is metadata-only.
- R7-10: `EnumPayload` effect is `ReadMemory`.
- R7-11: duplicate `PtrEq/PtrNe` result check removed.
- R7-12: review files saved; ledger M8 still in progress pending PASS.

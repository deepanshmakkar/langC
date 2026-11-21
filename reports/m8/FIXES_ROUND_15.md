# M8 fixes — review round 15

- Owner provenance/debug decisions recorded in `OWNER_DECISIONS_M8.md` and ledger.
- Enum C1: proof block must strictly dominate payload; payload has exactly one predecessor, which is the proof block; true edge targets payload and false edge does not.
- Aggregate copy/move canonicalize through `ptr.qualify`, `ptr.reinterpret`, zero/nonzero `ptr.offset`, same-root aliases reject unless distinct known `field.addr`; `aggregate.copy` requires a Copy source (mutable FatRef/pointer fields reject); moves not treated as copies.
- Debug: `renameValues` leaves `DbgValue`/`DbgDeclare` operands untouched.
- Descriptor loop fix: forward predecessors seed loop headers, allowing preheader store → loop load while uninitialized entry path still rejects.

# M8 fixes — review round 14/16

- M2: all FatRef fields make an aggregate non-Copy for `aggregate.copy`.
- C2/descriptor: must-analysis now uses a universe of descriptor slots as the top value for non-entry blocks and intersects all predecessors; this rejects uninitialized side entries while keeping preheader-store loop loads initialized.
- Remaining: enum alias invalidation (C1), field.addr provenance (M1), phi-stack renaming (M3), enum last-make ordering (m1), positive gate fixtures (m2). No commit.

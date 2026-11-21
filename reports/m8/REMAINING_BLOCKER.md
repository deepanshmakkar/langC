# M8 remaining blocker

C2 and M1 are not closed. The current enum `storage_key` follows only pointer wrappers; correct `field.addr` provenance and last-write ordering require a byte-range/provenance dataflow, not a block-ID heuristic. No safe minimal patch was applied because block-ID, depth-first or block-order ordering cannot prove the required branch/loop semantics, and changing `canonical` to a root-only key would wrongly reject disjoint fields.

C1 invalidation and M2 entry-definition fixes remain in the worktree. Full gate evidence on the current tree is not available. M8 is uncommitted; no M9 work was started.

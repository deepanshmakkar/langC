# Bridge review round 3 fixes

Base: `c8139176bfb88499c3d2e8742c15da72473bcb4c`

- M1: const initializers are rewritten through module imports and own-module symbols; module const identity/import/alias/visibility covered. Cycle produces one E0305.
- M2: root `crate` self-import no longer reports a false cycle; completed modules are tracked separately from the visiting set.
- M3: CTFE failures are poisoned; missing operands no longer add E0305 cascades; a 60-deep chain reports one E0703.
- M4: cumulative 64 MiB const budget proxy added alongside the step/depth bounds.
- M5: `Bridge.diff` regenerated after all edits and `diff.sha256` recomputed at handoff.
- M6: bridge contract now covers module constants, const cycles, root crate import, CTFE cascade, unreadable module diagnostics, bundled paths and module JSON spans (29 checks).
- m1: header-mismatch expected identity is marked failed to suppress downstream E0201.
- m2: failed/cyclic consts suppress E0201 at use sites.
- m3: no-source human diagnostics omit the root snippet; JSON selects the diagnostic’s module source.
- m4: short reads/directories are rejected instead of producing empty sources.

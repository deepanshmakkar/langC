I'll start by reading the governing documents and verifying the artifact identity.Artifact hash matches. Now reading governing docs and verifying the diff matches the working tree.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 3  MINOR: 2

**Findings**

- **C1 — Enum proof still bypassable by aliasing mutation between compare and payload.** `src/ssa/typed.cpp:1628-1634` only invalidates an `EnumMake` whose destination is exactly the proven pointer; `src/ssa/typed.cpp:1698-1709` and `:1717-1725` invalidate only `Store/Memcpy/Memmove/Memset/Call*`. Verified `ACCEPT` for both:
  - `q = ptr.reinterpret.unsafe(d)`; tag compare `enum.tag(d)==v0`; then `enum.make(q, v1, ...)`; then `enum.payload(d, v0)`.
  - `aggregate.copy(d, other_enum)` after the compare.

  This violates “dominating matching make / aliasing mutation invalidates” and permits a `v0` payload pointer into `v1`-tagged storage. Fix: track root identity/aliases and invalidate on any may-write to the enum, including `EnumMake` through qualify/reinterpret and `AggregateCopy/Move`. Acceptance: both probes throw.

- **C2 — Fatref descriptor analysis accepts an uninitialized side-entry path.** `src/ssa/typed.cpp:1000-1010` filters predecessors to `predecessor < block.id` before intersecting descriptor states. Verified `ACCEPT` for CFG `0→{1,4}`, `1: store→2`, `2: load→{3,5}`, `3→2`, `4→5`, `5→2`: path `0→4→5→2` reaches the load without initializing the descriptor. This is unsound for multi-entry/irreducible loops. Fix: sound must-analysis over all predecessors or reject irreducible/multi-entry loops. Acceptance: probe rejects.

- **M1 — Aggregate alias check misses `field.addr` of a reinterpreted base.** `src/ssa/typed.cpp:1464-1471` checks only direct reinterpret operands; `src/ssa/typed.cpp:1486-1507` canonicalizes only direct qualify/reinterpret/offset chains. Verified `ACCEPT` for `x = ptr.reinterpret.unsafe(a); f0 = field.addr(x,0); f1 = field.addr(a,0); aggregate.copy(f0,f1)` — the same subobject, not disjoint. Violates spec 03:110 non-overlap and owner “unsafe provenance assumes aliasing.” Fix: canonicalize provenance through `field.addr`/`element.addr` bases or reject unsafe-derived bases unless disjointness is proven. Acceptance: probe throws.

- **M2 — Aggregate containing a const FatRef is treated as Copy.** `src/ssa/typed.cpp:1511-1513` returns `!type.mutable_qualifier`, so `Aggregate{FatRef const}` is Copy; `aggregate.copy` accepts it without creating a fresh carrier. `OWNER_DECISIONS_M8.md:3` says “reference-containing aggregates not Copy”; spec 03:128 forbids generic copying of a live descriptor unless metadata is preserved. Fix: no FatRef is Copy for `aggregate.copy`; require a fresh-carrier copy operation. Acceptance: probe throws.

- **M3 — `renameValues` rewrites uses of intermediate-block redefinitions to an earlier phi value.** `src/ssa/typed.cpp:1898-1919`: for each phi block, every dominated use block resets `current` to the phi value and scans only that block; redefinitions in intervening dominated blocks are ignored. Probe with `x` defined in blocks 0,1,2,4, phi at 3, use of block4’s definition in block5 produced `renamed operand=9 expected=7 WRONG`, and `verify` accepted. This is the unresolved round-13 M1. Fix: per-block reaching-definition/phi-stack renaming. Acceptance: the block5 use remains the block4 definition.

- **m1 — Valid enum overwrite is falsely rejected.** `src/ssa/typed.cpp:1628-1634` sets `invalidated` for any dominating different-variant `EnumMake` and never clears it after a later matching make; `:1698-1701` invalidates any post-payload `EnumMake`, even same-variant. Verified `REJECT` for `enum.make v1; enum.make v0; tag==0; payload v0`, which is valid. Fix: use the last dominating make before the tag read; only later writes invalidate. Acceptance: probe accepts.

- **m2 — Gate evidence lacks positive coverage of the new functionality.** `tests/unit/ssa_ir_test.cpp:553` and `:561` are the only enum tests and both expect malformed input; there are no valid-proof, `renameValues`, aggregate-provenance/Copy, or fatref-loop tests. The reported 9×19/19 pass therefore does not cover these paths. Add the probes above to the suite.

**Positive checks confirmed**

- Identity: HEAD `36e4df34f662`; diff sha256 `9eafd6c7…0ba04` matches `reports/m8/M8.diff`; no repository edits.
- Valid separate enum proof: `ACCEPT`; same-block proof: `REJECT` (“bypass predecessors”); exact later different-variant make: `REJECT`.
- Qualify, dynamic-offset, and zero-offset same-root aggregate copies: `REJECT`; distinct fields and two opaque params: `ACCEPT`.
- Mutable FatRef and pointer-field aggregate sources: `REJECT`.
- Debug renaming: `dbg.value` operand untouched; normal use renamed. `PASS`.
- Fatref preheader-store loop: `ACCEPT`; no-store loop: `REJECT`.
- `reports/m8/test_counts.tsv` 9 configs × 19/19; `reports/m8/checks.tsv` all PASS, 0 failures. Full 9-config gate not rerun, per instruction.

**Evidence**: `reports/m8/M8.diff`, `reports/m8/REVIEW_ROUND_13.md`, `reports/m8/FIXES_ROUND_15.md`, `reports/m8/OWNER_DECISIONS_M8.md:3`, spec 03:110/128, spec 01:258; probe outputs from `/home/debianuser/review_scratch` (`enum_alias_make2`, `reint_field`, `rename_probe`, `zero_offset`, and the earlier `m8_probe` run).

C1/C2 are verifier false-accepts with type/lifetime safety impact; M3 is silent wrong SSA but the API is not yet wired into the driver. The test gap is why the gate evidence does not catch any of these.
# M8 code fixes, round 12 (round-11 review findings)

Source review: `reports/m8/REVIEW_CODE_ROUND_11.md` (NEEDS_CHANGES, 0/2/1). The extent gap remains
the open owner decision in `reports/m8/OWNER_BLOCKER_ROUND_7.md`.

## F1 — carrier identity propagates through pointer projections (MAJOR)
- `src/ssa/typed.cpp`: any pointer result of `element.addr`, `ptr.qualify`, `ref.to.raw` or
  `ptr.offset.unsafe` inherits the `pointer_carrier` origin of its base operand. The
  `element.addr` branch therefore also covers chains: nested `element.addr` and offsets from a
  `fatref.data` remain bound to the originating carrier and length.
- Fixtures `element_addr_projection_chain` (fatref.make → fatref.data → element.addr →
  element.addr with an overlong proof) and `element_addr_offset_chain` (fatref.data →
  ptr.offset.unsafe → element.addr with an overlong proof) both reject with
  `"SSA element address length mismatch"`. Disabling the inheritance turns the suite red
  (`no throw`).
- `reports/m8/BLOCKER_DESIGN.md` §8 records the propagation and that the offset amount itself is
  not bounded by this IR.

## F2 — malformed carrier id is a diagnostic, not an out-of-range read (MAJOR)
- The `element.addr` length check now resolves the id through `findCarrier` and rejects an
  unknown id with `"SSA element address carrier id out of range"` before dereferencing.
- Fixture `element_addr_carrier_out_of_range` (`fatref.data` carrier 999, empty carrier table,
  matching proof) exits with the diagnostic. Reverting to direct vector indexing segfaults on
  this fixture (rc 139), so the guard is pinned.

## F3 — valid-relation fixture for the length check (MINOR)
- `element_addr_carrier_length` now builds its fat reference with `fatref.make` (carrier length
  `Iconst 1`, data parameter) instead of projecting a fat-reference parameter, so it fails at
  `"SSA element address length mismatch"` rather than at the projection identity check. Deleting
  only the length require turns the suite red with `no throw`.

## Evidence
- `bash reports/m8/run_checks.sh` → `reports/m8/checks.tsv` 78 PASS / 0 FAIL (including
  `diff-check`); `reports/m8/test_counts.tsv` 9 configurations 19/19; logs under
  `reports/m8/logs/` (git-ignored).

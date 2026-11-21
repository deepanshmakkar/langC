# M8 code fixes, round 13 (round-12 review findings)

Source review: `reports/m8/REVIEW_CODE_ROUND_12.md` (NEEDS_CHANGES, 0/3/1). The extent gap remains
the open owner decision in `reports/m8/OWNER_BLOCKER_ROUND_7.md`.

## R12-F1 — carrier propagation iterates to a fixpoint (MAJOR)
- `src/ssa/typed.cpp`: the pointer-origin map is rebuilt until stable (bounded by the value count),
  so a projection defined later in `function.blocks` order is still found. Disagreeing origins
  become `kNoValue` and are rejected at `element.addr`.
- Fixture `element_addr_order_chain` (phi merged from two projections in later-vector blocks);
  limiting the iteration to one round turns the suite red.

## R12-F2 — propagation covers `field.addr`, `select` and `phi` (MAJOR)
- `field.addr` inherits its base origin; `select` merges both value operands; phi destinations
  merge their incoming values. Equal origins propagate; conflicting origins are marked ambiguous
  and `element.addr` on them fails with `"SSA element address carrier origin is ambiguous"`,
  a conservative reject documented in `reports/m8/BLOCKER_DESIGN.md` §8.
- Fixtures `element_addr_field_chain`, `element_addr_select_chain`, `element_addr_phi_chain`,
  `element_addr_ambiguous_origin`. Removing any of the three propagations turns the suite red.

## R12-F3 — no read before the arity check (MAJOR)
- The propagation block skips instructions with no operands; the structural checks still emit the
  arity diagnostic. Fixture `element_addr_without_operand` exits normally with a diagnostic.
- The dominance diagnostic now includes the value and blocks involved.

## R12-F4 — carrier-mismatch require pinned (MINOR)
- Fixture `element_addr_carrier_mismatch`: two carriers of equal length, `fatref.data` of carrier 0
  with a proof naming carrier 1; deleting the carrier require makes the fixture accept, which
  fails the fixture (reviewer mutation M6b).

## Evidence
- `bash reports/m8/run_checks.sh` → `reports/m8/checks.tsv` 78 PASS / 0 FAIL (including
  `diff-check`); `reports/m8/test_counts.tsv` 9 configurations 19/19; logs under
  `reports/m8/logs/` (git-ignored).

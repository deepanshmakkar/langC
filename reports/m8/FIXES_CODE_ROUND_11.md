# M8 code fixes, round 11 (round-10 review findings)

Source review: `reports/m8/REVIEW_CODE_ROUND_10.md` (NEEDS_CHANGES, 0/1/2). The extent gap remains
the open owner decision in `reports/m8/OWNER_BLOCKER_ROUND_7.md`; nothing here changes it.

## F1 — `element.addr` on a projected data pointer respects the carrier length (MAJOR)
- `src/ssa/typed.cpp`: pointer results of `fatref.data` and `slice.element.addr` are recorded in
  `pointer_carrier`; an `element.addr` whose base carries one of those ids must use that carrier
  (`"SSA element address carrier mismatch"`) and its proof length must equal the carrier length
  (`"SSA element address length mismatch"`).
- Fixture `element_addr_carrier_length`: carrier length `Iconst 1`, proof length `Iconst 1000`,
  index `999`; the probe shape from the review is now rejected. Disabling the branch turns the
  suite red.

## F2 — every instruction's first result matches its declared type (MINOR)
- `src/ssa/typed.cpp`: the central rule now applies to any instruction with results
  (`if (!inst.results.empty())`), not only single-result ones, so checked arithmetic cannot
  declare an unrelated `Instruction::type`.
- Fixture `checked_inst_type_lie` (`iadd.checked` declared `ptr<u8>`, `i32` operands and results);
  narrowing the rule back to `hasOneResult` turns the suite red.

## F3 — fixture evidence corrected (MINOR)
- `slice_bounds_length_mismatch` now uses carrier length `Iconst 1` (proof length `Iconst 1000`,
  index `999`), matching the round-8 claim in `reports/m8/FIXES_CODE_ROUND_9.md`.

## Evidence
- `bash reports/m8/run_checks.sh` → `reports/m8/checks.tsv` 78 PASS / 0 FAIL (including
  `diff-check`); `reports/m8/test_counts.tsv` 9 configurations 19/19; logs under
  `reports/m8/logs/` (git-ignored).

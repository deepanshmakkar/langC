# M8 code fixes, round 14 (round-13 review findings)

Source review: `reports/m8/REVIEW_CODE_ROUND_13.md` (NEEDS_CHANGES, 0/1/3).

## R13-F1 / F2 — arity before operand reads (MAJOR)
- `src/ssa/typed.cpp`: the element-address proof loop rejects anything but exactly two operands
  before touching `operands[0]` / `operands[1]` (`"SSA element address malformed"`).
- Fixtures `element_addr_zero_operand_proof`, `element_addr_one_operand_proof`,
  `slice_element_addr_zero_operand_proof` carry a valid bounds proof so they reach that check;
  `build/asan-ubsan/langc_ssa_ir_tests` exits 0 (previously UBSAN null-pointer / ASAN abort).
  Removing the arity require makes the suite segfault.

## R13-F3 — origin propagation for element.addr / slice.element.addr (MINOR)
- Fixtures `element_addr_chain_operand` and `element_addr_slice_operand` build a valid base
  projection and then an over-long outer `element.addr`; removing the `ElementAddr`
  propagation case makes the first accept, and removing the `SliceElementAddr` case makes the
  second accept (both `no throw`, suite red).

## R13-F4 — report accuracy (MINOR)
- `reports/m8/CODE_REVIEW_REQUEST.md` now records the actual review history and the current round.
- The carrier-mismatch claim in `FIXES_CODE_ROUND_13.md` now states the observed behaviour
  (accept, not a length error).

## Evidence
- `bash reports/m8/run_checks.sh` → `reports/m8/checks.tsv` 78 PASS / 0 FAIL;
  `reports/m8/test_counts.tsv` 9 configurations 19/19.

## R14-F5 — slice chain fixture operand and claim (MINOR)
- `element_addr_slice_operand` now passes the `fatref.make` result (`fat_value`), not its
  `fatref.data` pointer, to `slice.element.addr`, so the fixture is a legal slice origin chain.
- Deleting the `SliceElementAddr` propagation case now makes the fixture accept
  (`no throw`, suite red), as stated in `reports/m8/FIXES_CODE_ROUND_14.md`.

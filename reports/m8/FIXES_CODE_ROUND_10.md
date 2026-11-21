# M8 code fixes, round 10 (round-9 review findings)

Source review: `reports/m8/REVIEW_CODE_ROUND_9.md` (NEEDS_CHANGES, 1/1/3). The extent gap
remains the open owner decision in `reports/m8/OWNER_BLOCKER_ROUND_7.md`.

## C1 — declared result type must equal the SSA value type (CRITICAL)
- `src/ssa/typed.cpp`: central check in the per-instruction loop:
  `if (hasOneResult(inst)) require(sameType(type_of(inst.results[0]), *inst.type),
  "SSA result type mismatch")`. This closes the type-confused OOB store (a `u8` slice
  element address whose result value was declared `ptr<u64>`).
- Fixture `result_type_confusion` (slice element address, declared `ptr<u8>`, result value
  `ptr<u64>`); removing the check turns the suite red.
- Fixtures that intentionally retyped an instruction now retype its result value too.

## M1 — projections reject unproduced fat references (MAJOR)
- `carrier_identity` now requires a producing instruction; fat-reference parameters (and
  phis) have no carrier identity in this IR and are rejected by
  `fatref.data`/`fatref.length`/`slice.element.addr`.
- Fixture `fatref_parameter_projection`; restoring the parameter tolerance turns the suite
  red.
- `reports/m8/BLOCKER_DESIGN.md` §8 records the restriction.

## m1 — string Iconst pin (MINOR)
- Fixture `string_non_constant_length_with_global`: valid immutable `global.addr` data plus a
  parameter length; removing the `Iconst` requirement turns the suite red. The earlier
  fixture failed on the `global.addr` check first, which is now stated in
  `reports/m8/FIXES_CODE_ROUND_9.md` as superseded.

## m2 — null-pointee values are now unrepresentable (MINOR)
- The C1 result-type check also rejects values declared with a null-pointee pointer
  (`sameType` returns false without pointees), so `stack.addr`/`global.addr` can no longer
  define one. Fixture `null_pointee_stack_addr` expects `"SSA result type mismatch"`.
- The `ptr.reinterpret.unsafe` operand-pointee requirement is therefore defence in depth;
  the comment and BLOCKER_DESIGN §8 now say so.

## m3 — fixture matches its report (MINOR)
- `slice_bounds_length_mismatch` now uses index `Iconst 999`, bound `Iconst 1000`, carrier
  length `Iconst 1`.

## Evidence
- `reports/m8/run_checks.sh` → `reports/m8/checks.tsv` 78 PASS / 0 FAIL (including
  `diff-check`); `reports/m8/test_counts.tsv` 9 configurations 19/19; logs in
  `reports/m8/logs/` (git-ignored).

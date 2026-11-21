# M8 round 17: extent model findings fixed

- F1 (unknown contributors): `Origin::unknown` marks a value with a caller-provided contributor
  (pointer/FatRef operand with no tracked origin) through `select`/`phi`/projections. Such values
  are accepted unchecked and never promoted to a verified extent; conflicting *known* origins are
  still rejected as ambiguous. Fixtures `select_stack_param_extent` (accept with claimed length 2)
  and `select_two_stack_origins` (ambiguous).
- F2 (declared-global length rule): fixture `global_extent_oversized` (declared size 4, i32,
  proof length 2 → `SSA element address extent length mismatch`); removing the extent assignment
  turns the suite red.
- F3 (malformed sizes): non-divisible global size now rejects with
  `SSA global size is not a multiple of the element size` (fixture `global_size_not_multiple`,
  size 6); a zero-size element rejects with `SSA element address element size is zero`
  (fixture `zero_size_element`).
- F4 (same-kind ambiguity): `select_two_stack_origins` merges two stack allocations and expects
  `SSA element address origin is ambiguous`.
- F5 (accuracy): the stack extent is one element by the `element.addr` type rule and the
  allocation id is opaque identity, not an allocation size; `FIXES_CODE_ROUND_16.md` corrected.
  Dynamic allocation extents remain lowering/caller obligations per
  `reports/m8/OWNER_DECISION_EXTENTS.md`.

Mutations verified red: dropping the unknown-contributor branch, the global extent assignment,
the ambiguity require, the zero-size require, or the divisibility require.

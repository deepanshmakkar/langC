# M8 code fixes, round 6 (round-5 review findings)

Source review: `reports/m8/REVIEW_CODE_ROUND_5.md` (NEEDS_CHANGES, 0/3/5).

## F1 — descriptor copy/move metadata (MAJOR)
- `src/ssa/provenance.cpp` transfer for `fatref.store`: the old branch erased the
  source carrier when `copy_transfer` was true (inverted) and validated nothing in the
  false branch.
- Now both modes require `source_carrier`/`destination_carrier`, reject
  `destination_carrier != inst.carrier`, and only a move (`copy_transfer == false`)
  erases the source carrier entries; a copy keeps the source live.
- Fixtures: `descriptor_copy` (copy keeps the source load valid; flipping the flag to
  move rejects the source load), `descriptor_transfer_metadata` (missing destination).

## F2 — unpinned checks (MAJOR)
Each check now has a negative fixture in `testVerifierPinMatrix`:

| Check | Fixture | Diagnostic |
|---|---|---|
| join does not keep a Definite cell | `enum_merge_origin`, `enum_merge_not_written` | guard/location match |
| `fatref.load` carrier equality | `descriptor_carrier_mismatch` | uninitialized |
| slot type vs carrier | `descriptor_slot_type` | `fatref.store malformed` |
| `fn.addr` result type | `fnaddr_result` | `fn.addr` |
| indirect arity | `indirect_arity` | arity mismatch |
| indirect argument type | `indirect_argument` | argument type mismatch |
| indirect result type | `indirect_result` | result type mismatch |
| memcpy destination descriptor | `memcpy_descriptor_destination` | live descriptor |
| slice shape/type | `slice_from_array` positive + type mutation | `slice.from.array` |
| char compare | `char_predicate` | `char.icmp` |

The `offset % 8` slot check is defensive (typed `FatRef` fields are 8-aligned); it is
documented in the code and in `BLOCKER_DESIGN.md` §8. `testRemainingOpcodeFamilies`
now pins the reachable catalogue diagnostic instead of a bare throw; the char predicate
is pinned by a minimal function because the effect pass shadows the opcode smoke test.

## F3 — design §7 matrix rows
Added: differing-variant merge, Definite/NotWritten merge, cross-type enum guard,
insertvalue descriptor kill, zero-count memcpy accept, unit-only enum accept.
Rejected as unobservable/untestable and documented in §8: loop-header descriptor read
(always a conservative reject), payload join preference (origin drops before the
variant check), plain store over a descriptor (typed `store` rejects fatref values),
alignment guard (defensive).

## F4 — slice/string shapes and slot types (MINOR)
`slice.from.array` and `string.literal` now require exactly two operands, an element
type matching the data pointer, `usize` length, string mutability/`u8` element, data
and length ids equal to the carrier, and result type equal to the carrier's fat
reference. `fatref.load`/`fatref.store` compare the slot's declared fat reference with
the carrier/result.

## F5 — descriptor aggregates (MINOR)
`aggregate.make`/`insertvalue` remain conservative kills; an insertvalue fixture pins
the kill and the design note states that content is not validated.

## F6 — enum layout overflow (MINOR)
`layoutOf` uses `addOverflow` for `payload_offset + max_payload`. The guard is defensive
(all typed sizes are bounded) and documented.

## F7 — evidence bookkeeping (MINOR)
`reports/m8/M8.diff` stays git-ignored by design; the request now states the generation
command and asks the reviewer to verify the sha256 rather than an empty worktree diff.
The stale embedded hash was replaced.

## F8 — undocumented limits (MINOR)
Comments added for the aggregate-move variant fact, the tag `iconst` producer rule, and
the alignment guard; §8 documents the loop-header reject and the remaining limits.

## Gate
`reports/m8/checks.tsv`: 48 PASS, 0 FAIL (clang debug/release/asan/ubsan/asan-ubsan,
gcc debug/release, format, clang-tidy, unit and contract scripts, sanitizer binaries).
`reports/m8/test_counts.tsv`: 7 configurations, 19/19 each.

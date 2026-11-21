# M8 owner blocker (round 7): slice/string object extent model

Status: **OWNER_BLOCKER** for the typed-IR extent portion of round-6 finding
M8-R6-3. Everything else in round 6 is fixed (`reports/m8/FIXES_CODE_ROUND_7.md`).

## What the reviewer requires

Round 6 (`reports/m8/REVIEW_CODE_ROUND_6.md`, M8-R6-3) requires `slice.from.array`
and `string.literal` to prove the source object is large enough:

- `slice.from.array` (`03_IR_AND_OPTIMIZATION_SPEC.md:129`): pointer to `[T;N]` plus a
  compile-time `N`, and the object extent must be at least `N * sizeof(T)`.
- `string.literal` (`03:130`, `03:141`): immutable `.rodata` symbol with a **known size**
  of at least the literal length.

## Why this cannot be decided inside the current M8 model

The typed IR (`include/langc/ssa/typed_ir.h`) has no representation for object extents:

- `Type::Kind` has no array kind; `StackAddr` records only `allocation` id and a
  `pointer(pointee)` type, and `Function` has no allocation table with sizes.
- `GlobalAddr` records symbol ids as plain `usize` values; there is no symbol table with
  size or mutability, so "known size" cannot be looked up.
- `FatCarrier` records data/length values but no source extent.

Consequently a verifier can prove the *shape* of the operation (element type, `usize`
length, carrier ids, result type, compile-time length via `Iconst`, global-addressed
string data) but not that the object is large enough. Adding extent metadata
(`Function::allocations` with byte sizes, a global symbol table with size/immutability,
or an array type) is a typed-IR **model** change, not a defect fix, and the M8
authorization covers the approved root/offset/range model only.

## What is implemented now (no owner decision needed)

- `slice.from.array` requires a compile-time `Iconst` length operand (in addition to
  the existing element/usize/carrier/result checks).
- `string.literal` requires the data operand to be produced by `global.addr` and the
  length to be a compile-time `Iconst`.
- The slice positive fixture now uses length 1 over a single `i32` object, so it no
  longer asserts an undersized slice; the string positive uses a global address.

## Owner decision requested

Pick one:

1. Extend the typed IR with extent metadata (allocation sizes and a global symbol table
   with size/mutability), and require extent checks in the verifier; or
2. Declare that the typed IR is produced by trusted lowering, so `slice.from.array`
   and `string.literal` are trusted-shape operations and the verifier intentionally
   does not prove extents (documented limit), deferring extent proof to the lowering
   contract; or
3. Another explicit rule.

Until this decision, M8 cannot claim the round-6 finding fully resolved and must not be
committed.

# M8 blocker design, revision 4: enum definite-variant state and byte-range provenance

Status: design only. M8 remains uncommitted. No spec change. The findings this
design must clear are recorded in `reports/m8/REVIEW_DESIGN.md` (round 1:
C2-1..C2-8, M1-1..M1-7, S-1, S-2), `reports/m8/REVIEW_DESIGN_ROUND_2.md`
(M8D-1..M8D-14) and `reports/m8/REVIEW_DESIGN_ROUND_3.md` (M8D-12, N-1..N-4);
revision 1's text is quoted in `REVIEW_DESIGN.md`.

Requirement citations (S-1):
- `03_IR_AND_OPTIMIZATION_SPEC.md:62` (`enum.payload` needs a dominating matching
  variant proof or verifier-checked proof token) and `:116` (declared payload).
- `03_IR_AND_OPTIMIZATION_SPEC.md:106` (`ptr.reinterpret.unsafe` yields no
  validity/provenance proof), `:131` (`ptr.offset.unsafe` is an isize element count
  with the same pointee type), `:110`/`:128` (copy/non-overlap, fat-descriptor
  metadata), `:65` (`memcpy` non-overlap, `memmove` overlap), `:112` (`extractvalue`
  pointer to an aggregate subobject), `:207` (a call without a proven summary is
  `ReadMemory|WriteMemory|MayTrap|UnknownExternal`), `:211` (distinct stack objects do
  not alias), `:215` (unsafe provenance is not guessed).
- `SCOPE.md:523-524` (enum proof components and aliasing/unknown-call invalidation,
  owner amendment m06094) and `OWNER_DECISIONS_M8.md` (provenance/Copy rules, m06286).
- `SCOPE.md:511-521` (m04810: typed IR/model boundary; synthetic fixtures; no source
  syntax or semantic change).

## 1. Typed IR model additions (m04810 boundary only)

1. `Type` gains `bool is_enum = false`. Enum aggregate types are the only union
   representation in M8. `sameType` compares `is_enum` in addition to name/fields.
2. `Instruction` gains `std::uint32_t allocation = kNoValue`. `stack.addr` requires a
   non-null allocation identity; two `stack.addr` with the same id denote one frame
   object (root identity contract, like `CarrierId`). Global roots use the existing
   `global.addr` operand token as symbol identity: equal token iff one global symbol,
   different tokens denote distinct symbols (same producer invariant class as the
   `stack.addr` contract; recorded in `TRACEABILITY.md`, F5).
3. Verifier rejects `aggregate.make`, `insertvalue`, `extractvalue` and `field.addr`
   when the base pointer's pointee has `is_enum=true` (enums use `enum.*`;
   `field.addr` remains valid for structs that contain enum fields, including a
   `field.addr` whose *result* pointee is an enum). `aggregate.copy` and
   `aggregate.move` accept enum types.
4. `enum.make`, `enum.tag` and `enum.payload` require the pointee to be an aggregate
   with `is_enum=true`; the enum layout branch is selected only for `is_enum`
   aggregates. A non-enum struct therefore cannot be proven by the tag rule (M8D-1).
   `never` has no language layout (01:455); pass 2 models it as size 0/align 1 so range
   math is total (R8-1).
5. `ptr.offset.unsafe` requires both pointees non-null and the same pointee type as
   the base (`sameType(*inst.type->pointee, *operand_type(0).pointee)`, 03:131), so a
   qualifier change such as `*mut u64` -> `*const u64` is allowed and the element
   count is scaled by that pointee size; the delta is sign-extended from its declared
   integer width. A malformed null-pointee pointer is rejected, not dereferenced
   (R53-1).
6. `stack.addr` producer contract: equal `allocation` id iff one frame object;
   different ids denote distinct, non-overlapping frame objects; subobject addresses
   are formed with `field.addr`/`element.addr`/`ptr.offset`, never by a second
   `stack.addr` on the same object. `global.addr` carries the matching contract on
   its symbol token (equal token iff one symbol, distinct tokens distinct symbols).
   The verifier has no frame-object or symbol table and cannot check either contract;
   both are recorded as producer invariants in `reports/m8/TRACEABILITY.md`
   (M8D-6, F5).

No source syntax, sema, MIR or spec file changes. `fromSsa` emits scalar-only types, so
the driver projection is unaffected.

## 2. Layout (M1-2, M1-6)

`bool is_enum` selects enum layout; all other aggregates are C-like structs. Layout is
computed structurally; there is no user-visible layout API in M8.

- Scalar sizes/alignments: `i32/u32/f32/char` 4/4; `u8/bool` 1/1; `u64/usize/f64`
  8/8; pointer/function 8/8; `fatref` descriptor 16/8; `unit` 0/1; `never` 0/1 (no
  language layout, a conservative total model; zero-size ranges write nothing and
  never grant disjointness, 01:455/03:236, R8-1).
- Struct: fields in declaration order, each at `alignUp(offset, align(field))`;
  `fieldOffset(f)` is that offset; `size` is the total rounded to the struct
  alignment. An empty struct has size 0, alignment 1 and no fields (01:455, R9-2).
  Padding is not part of any field range.
- Enum: tag is `u32` at offset 0; `payloadOffset = alignUp(4, maxAlign(non-unit
  payloads))`; every non-unit variant payload is located at `payloadOffset` (union);
  enum size is `alignUp(payloadOffset + maxSize(payloads), max(4, maxAlign))`;
  a unit variant has size 0 at `payloadOffset`. Empty/unit-only enum: size 4, align 4.
- Union rule: there is no bare union type. A future union is `known=false` for
  aliasing until specified.
- ZST: size 0; a zero-sized range never grants disjointness.
- Overflow: layout and address arithmetic in checked `__int128`; anything outside the
  `i64` offset range or `u64` size range yields `known=false`, never a wrapped value.

## 3. Provenance (M1-1..M1-7)

```cpp
enum class RootKind : std::uint8_t { Allocation, Global, Symbolic };
struct Root { RootKind kind; std::uint32_t id; };
struct Provenance { Root root; bool known; std::int64_t offset; };
```

`Provenance` carries **no size**; ranges are computed per instruction (M1-2).
`known` qualifies only the offset. Evaluation is a memoized recursive walk of
definitions; result:

- Parameter: `root = Symbolic(param value)`, `known = true`, `offset = 0`.
- `stack.addr`: `Allocation(allocation id)`, known, 0.
- `global.addr`: `Global(global symbol token)`, known, 0.
- `ref.to.raw`, `ptr.qualify`: preserve the operand provenance exactly.
- `ptr.reinterpret.unsafe`: preserve the root, set `known = false` (M1-4). It never
  contributes to a disjointness proof; it aliases all offsets of its root.
- `ptr.offset.unsafe`: wild base stays symbolic; if the delta operand is not a
  constant `iconst`, same root with `known=false`; else
  `offset += delta * sizeof(result pointee)` (M1-3; signed isize delta), overflow =>
  `known=false`. `known=false` is sticky: a base with `known=false` stays `known=false`
  and only its offset may change, so reinterpret+offset cannot regain a key (R5-4).
- `field.addr`: pointee must be a non-enum struct and `field_index` valid; the base
  must be known-offset (a symbolic parameter base qualifies); result keeps the root
  and adds `structFieldOffset`, `known` unchanged; `known=false` only when the base
  offset is unknown, the base is reinterpret-derived, or the base pointee is an enum
  (rejected anyway) (M1-6, M8D-3).
- `element.addr`: constant index and known pointee size => `offset += index*sizeof`;
  dynamic/absent size or unknown base => same root, `known=false`.
- `slice.element.addr`: symbolic root, `known=false` (FatRef data provenance is not
  tracked in M8).
- `extractvalue` is a *value*, not a place: a pointer-typed field is a loaded pointer
  value, so its result is a fresh wild symbolic root (M8D-12, option a). A scalar
  result has no provenance. `extractvalue` on an enum base is rejected by section 1.3.
- Every other pointer result - `load`, `phi`, `select`, `call.*`, `int.to.ptr.unsafe`,
  `fatref.data`, `enum.payload`, `fn.addr`, `extractvalue`, unknown opcodes - is
  `Symbolic(result value)`, known, 0. It may alias every other root (see below).
  (An `enum.payload` result is a distinct symbolic pointer; a write through it may
  alias every enum proof because it is a different symbolic root.)

Alias:
- Different roots are disjoint only when both are non-symbolic and have different
  `(kind, id)` pairs (`Allocation` stack objects and `Global` symbols). Two symbolic
  roots, or a symbolic and a non-symbolic root, may alias (params, loaded,
  phi/select/call and int-to-ptr results may alias any object; distinct params are
  never assumed disjoint).
- Same root identity (same kind and id, including a symbolic pointer value and its
  `field.addr`/`element.addr`/`ptr.offset`/`ptr.qualify` derivatives): `known=false`
  on either side, or size 0 => may alias; both known => may alias iff the byte ranges
  intersect, using signed-`__int128` arithmetic. Known offsets of one symbolic root
  therefore can be disjoint (two fields or two constant elements of the same
  parameter); this is what makes M1-6 and C2-3 work for aggregate parameters
  (M8D-3).

A tag guard on `p` cannot prove a payload through a different symbolic root `q`;
writes through a different symbolic root may alias every key, while writes through the
same symbolic root kill the keys their ranges intersect. This is the "wild root"
required by M1-1 while keeping a stable key for C2.

No fixed point (M1-7): `phi`, `select`, `load` and `call` results are symbolic
identities and do not depend on their operands; every other rule depends on operands
already defined under SSA dominance. Evaluation is therefore acyclic. Malformed
cycles fail the existing dominance/definition checks before provenance is used.

## 4. Access ranges per instruction (M1-2, M1-5)

```cpp
struct AccessRange {
    Root root; bool known; std::int64_t offset; std::uint64_t size;
};
```

Computed from the instruction, never from a stored provenance size:

| Instruction | Written range |
|---|---|
| `store(p)` | provenance(p), `sizeof(*p)` |
| `enum.make(p,E,v)` | provenance(p), `sizeofEnum(E)` |
| `aggregate.make(p,T)` | provenance(p), `sizeof(T)` |
| `aggregate.copy/move(dst,src)` | provenance(dst), `sizeof(*dst)` (source read range: provenance(src), same size) |
| `insertvalue(dst,f)` | `provenance(dst).offset + structFieldOffset(f)`, `sizeof(field f)` |
| `fatref.store` | provenance(dst), 16 |
| `memcpy/memmove` | provenance(dst), count bytes |
| `memset` | provenance(dst), count bytes |
| `call.direct/indirect` | whole memory |
| any other `WriteMemory` | whole memory |
| other instructions | no write |

`memcpy/memmove/memset` count: a constant `iconst` gives the byte count and a normal
write range that kills aliasing keys (including a constant-count `memcpy`, F1); a
dynamic, missing or overflowing count makes the range `known=false` and means "kill
every key of the pointer's root" (and every key when the root is symbolic). A count of
0 writes nothing. For `memcpy` a dynamic count is rejected by the non-overlap check
(section 6) before any kill is observed, so that kill is unreachable there; it applies
to `memset` and `memmove` (which accept overlap, 03:65/F1). An access range whose end
leaves the `i64` offset range, or whose size leaves the `u64` range, is `known=false`
and never wraps (M8D-10). Ranges with size 0 are dropped before `Apply`, before the
kill and before the guard scan (F2). A kill after the tag read is what makes a guard
proof stale; a kill before a fresh tag read is overwritten by the tag refinement in
5.4, so a later payload is accepted on the fresh read (R5-1).

## 5. C2: per-key definite enum state (C2-1..C2-8)

Do not order makers and do not scan dominators for writes. Use a forward must-analysis
over enum storage keys.

### 5.1 Keys and lattice

The function's enum type list is the set of distinct `is_enum` aggregate types by
`sameType` (C2-4). A key is `(root, offset, size)` for a known range that is the
storage of an enum instruction. Keys are derived from enum operands, never from result
pointers (M8D-7):

- destination range of every `enum.make` = `provenance(operands[0])` + `sizeofEnum`,
- pointer range of every `enum.tag` / `enum.payload` = `provenance(operands[0])` +
  `sizeofEnum` of the pointee,
- destination and source ranges of every `aggregate.copy/move` whose pointee is enum
  (both operands).

Cell state per key: `NotWritten | Definite{variant, enum type} | Unknown`.
Join: `NotWritten` with `NotWritten` is `NotWritten`; `Definite(v,E)` with the same is
that state; all other pairs are `Unknown`. `Unknown` covers "written by a non-enum or
unaliasable write" and "no definite proof on every path".

Entry state: `NotWritten` for every key of the entry block. A block not reachable from
entry has `IN = Unknown` for every key, and all its payload queries reject (C2-8); the
verifier never assumes dead code is absent.

Fixed point: standard worklist over blocks; lattice is finite, transfer is monotone.

### 5.2 Transfer

`Apply(state, inst)`:

1. Compute written ranges per section 4. For a whole-memory write (call or unknown
   opcode) set every key to `Unknown`.
2. For each key that may alias any written range (section 3), set `Unknown`.
   A dynamic-count `memset`/`memmove` kills every key of that root (all keys for a
   symbolic root); a dynamic `memcpy` never reaches `Apply` because section 6 rejects
   it first (F1).
3. For `enum.make(p,E,v)` with a known destination range `r`: if `r` is a key, set
   `Definite{v,E}`.
4. For `aggregate.copy/move(dst,src)` with enum pointee `E`: before step 2, collect
   every key `k` inside the source range whose state is `Definite{v,E}`; after step 2,
   map it to `(dst.root, dst.offset + (k.offset - src.offset), k.size)` and set
   `Definite{v,E}` when that destination range is a key and both ranges are known
   (C2-5). No propagation for a non-enum copy; destination enum keys become `Unknown`
   (conservative, documented).

The transfer is replayed instruction by instruction, so an in-block write after a make
or before a payload is always seen (C2-2).

Block out state is the fold over all instructions. Edge state is `OUT` plus the guard
refinement in section 5.4. `IN[B] = join` over the edge states of all predecessors
(R5-5).

### 5.3 Payload check

At `enum.payload(p,E,v)` in block B at instruction i:

1. Compute `S = IN[B]` then `Apply` over instructions `[0, i)`.
2. `r = provenance(p) + sizeofEnum(E)`. Reject if `r` is not known (including
   reinterpret-derived pointers) or not a key.
3. Require `S[r] == Definite{v,E}`. `NotWritten`, `Unknown`, another variant or
   another enum type all reject.
4. Keep the existing proof-shape checks: `proof.enum_variant`, exact guard, guard block
   strictly dominates and is the only predecessor of B, true edge targets B, false edge
   does not.
5. The guard/tag-read shape is validated in the structural loop; the matching tag
   read is identified by provenance key (not SSA value identity) in the second pass
   (C2-7, 5.4).

There is no separate "matching make" or "last make" scan: the definite state is the
proof. A matching make in the guard block is accepted (C2-6); an unrelated store to a
different allocation root does not kill the key (C2-6); a write to an aliasing root
does (C1/C2-1).

### 5.4 Guard refinement and external enums (C2-3, C2-7, M8D-4, M8D-8)

For a `cond_br(guard, true, false)` in block `G` where `guard` is an `icmp eq` of the
`enum.tag` result with an `iconst` variant `v` (`bool.eq` cannot occur: `enum.tag` is
u32 and pass 1 requires bool operands, F6):

- The `enum.tag` instruction `read` must precede the compare (dominate the compare, or
  be earlier in `G`), the tag operand `q` must be a valid pointer, and the tag pointee
  must have `is_enum=true`. Let `E` be the tag read's pointee enum type. The tag read
  is fresh by construction: the compare consumes its result.
- Refine on the true edge only when **no write aliasing `key(q,E)` occurs between the
  tag read and the true edge**. Scan `S = {read_block} ∪ (Forward ∩ Backward)`:
  `Forward` is reachable from a successor of `read_block` in the CFG with `read_block`
  removed; `Backward` is the blocks that can reach `G` in the CFG with `read_block`
  removed (`G` included). For `read_block` scan only instructions after `read`'s
  index; for every other block scan all instructions. Cycles among non-read blocks
  are still scanned; only paths that re-enter `read_block` are exempt, because that
  re-entry re-executes the tag read and any earlier store is overwritten (N4B-1,
  N4B-2). A latch whose every path to `G` goes back through `read_block` is not in
  `Backward` and is not scanned; a sibling block on a cycle `H->B->H` that can still
  reach `G` without re-entering `read_block` is in both sets and is scanned. If none
  of the scanned instructions writes a range that may alias `key(q,E)`, set the key
  to `Definite{v,E}` regardless of the incoming state (`NotWritten`, `Definite` or
  `Unknown`): the guarded read proves the current tag at the edge, and an earlier
  aliasing write before the read is irrelevant (C2-3, M8D-4).
- If some scanned instruction writes an aliasing range, leave the `OUT[G]` state
  unchanged and do not refine (a stale `Definite{w,E}` stays and rejects at 5.3).
  The scan is run unconditionally; the state only decides what the dirty case
  retains. No fast path is assumed: if a future opcode maps an aliasing write to
  `NotWritten` instead of `Unknown`, the scan still rejects it (M8D-13/N-3).
- The refined cell records `E`, the tag read's pointee. A payload whose declared enum
  type `E'` differs from `E` rejects at 5.3 even when the key and size match; two enum
  types of equal size therefore cannot cross-prove.
- Key matching uses `provenance(q)` and the enum extent, so `ptr.qualify(e)` matches
  `e`; a reinterpret-derived tag read has `known=false` and therefore cannot refine or
  prove (conservative limit under 03:106 / M1-4).

This is the verifier-checked tag-comparison proof token of 03:62. Externally
initialized enums (parameters, aggregate fields reached through a parameter, loads
followed by a fresh tag read) are accepted after a clean tag guard with no intervening
write (C2-3). A payload through a different symbolic pointer is not proven by a guard
on `p`, because keys are per symbolic root.

### 5.5 Removals (C2-6)

Delete from `src/ssa/typed.cpp`'s `EnumPayload` case: `storage_key`, the dominator
walk and `last_make_order`/`last_make_variant`, `matching_make`, `matching_tag_guard`
as the proof itself, the `invalidated` flag and the two blanket scans (post-payload
`EnumMake` scan and dominated-store/copy/call scan). The C1 property is re-implemented
by the range-based kill in 5.2, not by the deleted code; the C1 test shapes (aliasing
`enum.make` through qualify/reinterpret after the compare, `aggregate.copy(d, other)`
after the compare, and a bypass predecessor) are written as tests before M8 is
evidenced. Keep the proof-shape `require`s in the structural loop.

## 6. Integration (M8D-2)

`verify(const Function&)` runs two passes:

1. The existing structural loop validates operands, types, dominance and every
   proof shape, including the new `is_enum` requires, the `ptr.offset.unsafe`
   same-pointee require, and `stack.addr` allocation presence. No layout or key is
   computed here, so a malformed `enum.make` variant fails with the existing
   diagnostic and never indexes `fields[variant]`.
2. Only after the loop succeeds: build layout, provenance and access ranges, then
   reject overlapping `aggregate.copy/move` and `memcpy` (same disjointness;
   `memmove` permits overlap, 03:65/M8D-11; a dynamic-count `memcpy` is therefore
   rejected here, before any enum kill, and its §4 kill is unreachable), then build
   enum keys, the enum dataflow and the payload definite-state check. This order
   makes a dynamic-count `memcpy` fail with the non-overlap diagnostic, not a
   payload diagnostic (F1). Reuse the existing local `cfg` and
   `dominates`; the new `provenance.cpp` exposes only pure helpers (layout,
   `Provenance`, `AccessRange`, `Apply`, `join`, key construction) and no proof-shape
   logic.

- New helper `include/langc/ssa/provenance.h` + `src/ssa/provenance.cpp`; add the
  source to the explicit `langc_ssa` list in `CMakeLists.txt:136-138`.
- `AggregateCopy/Move` and `memcpy` reject unless the destination and source access
  ranges are disjoint by section 3; a zero-length `memcpy` (constant count 0) is
  accepted without a disjointness proof, while a zero-size `aggregate.copy` still
  fails the disjointness check (size 0 never grants disjointness; F2). `memmove`
  permits overlap (03:65/M8D-11, N-1).
- The M2 entry-definition fix stays; the C1 property is re-implemented by the
  range-based kill (5.2) and its three shapes become tests.
- Complexity: provenance `O(V)`; enum dataflow
  `O(iterations * B * (I + U))` with `U` = enum sites; each guard's cleanliness scan
  is two reachability runs over `B` blocks and their instructions, `O(B + I)` per
  guard (the `Forward ∩ Backward` set of 5.4), acceptable for M8 IR scale.

## 7. Tests (S-2, M8D-13)

C2 positives:
- single make + guard + payload; repeated same-variant make; branch both `v0`; loop
  body `v0`; same-block make before payload; make in the guard block; unrelated
  `store` to another stack object between guard and payload; moved enum and copied
  enum; tag read through `ptr.qualify`; `enum.make` through `field.addr` of a symbolic
  parameter struct followed by tag + payload; external enum parameter after a fresh
  tag read that follows an earlier aliasing `store`/unknown call (M8D-4); the same
  fixture with the write between the tag read and the `cond_br` rejected; a write in
  the guard block after the compare rejected; a fresh tag read after an
  `aggregate.move` of a struct containing the enum accepted.
- a unit variant payload (no result) and a unit-only enum; a `*const E` tag/payload
  (N-4).
- loop-back-to-`read_block` shape: read block is a loop header `R`, back edge `H->R`
  with `store(e,v1)` in `H`, guard block dominated by `R`; the guard proof is accepted
  and the latch `H` is not scanned; accepted also with a write before the read in `R`
  (index exception). Fails if `H` is scanned or if `R`'s pre-read write is scanned
  (N-4b, N4B-1).

C2 negatives:
- P4 stale `v0` after `v1`; reversed IDs; merge `v0`/`v1`; back-edge `v1`; loop with a
  potentially clobbering write; clobbered sibling path (C2-1); store after make in the
  same block (C2-2); cross-type enum make at the same bytes (C2-4); moved/copied enum
  with an unknown-variant source (C2-5); payload in an unreachable block (C2-8);
  payload through a second symbolic pointer after a guard on the first; two enum types
  of equal size with the tag read on the other type (M8D-8); `enum.make`/`enum.tag`/
  `enum.payload` on a non-`is_enum` aggregate (M8D-1); `extractvalue` of an enum
  aggregate; a make through an `extractvalue` pointer of a pointer-typed field with
  the guard on the original field (M8D-12 Holder shape) rejected.
- loop with an aliasing `enum.make` in a sibling block on a cycle that can reach `G`
  without re-entering the read block (round-7 N4B-2 shape: `R: tag; br H`, `H: br B
  or G`, `B: make(e,E,v1); br H`, guard in `G`, payload in `P`): the block `B` is in
  `Forward ∩ Backward` and the payload rejects; an implementation that scans only
  simple paths misses it and accepts (N4B-2).
- C1 shapes, written as tests: aliasing `enum.make` through qualify or reinterpret
  after the compare; `aggregate.copy(d, other)` after the compare; a bypass
  predecessor.

M1 positives:
- distinct stack allocation ids; distinct fields of a non-union struct; distinct
  constant element indices; zero-offset `ptr.offset`; `ptr.qualify` preserves a range;
  `field.addr(param, f0)` vs `field.addr(param, f1)` accepted for `aggregate.copy`
  (same symbolic root, disjoint known offsets, M8D-3); constant element indices on a
  parameter base accepted; `p:*mut u64`, `memcpy(p, ptr.offset.unsafe(p,2), 8)`
  accepted ([0,8) vs [16,24)); a byte-scaled implementation gives [2,10) and rejects
  (R8-2); `ptr.offset.unsafe` from `*mut u64` to `*const u64` with a
  constant delta verifies (qualifier-only change allowed by 03:131, R53-2);
  `make(e,v0)`, constant-count `memcpy` over `e`, then a
  fresh tag read + guard + payload accepted (the fresh read proves the current tag;
  03:62, M8D-4, R5-1).

M1 negatives:
- two params; param vs local; loaded pointer; phi/select result; `int.to.ptr.unsafe`;
  `ptr.reinterpret.unsafe` and `field.addr` of a reinterpreted base; dynamic
  `ptr.offset`; same allocation id self-overlap; overlapping ZST; with
  `P:*mut {u64,u64,u64}`, `field.addr(P,2)` ([16,24)) vs
  `ptr.offset.unsafe(field.addr(P,0),2)` ([16,24)) rejected as overlapping; byte
  scaling would give src [2,10) and wrongly accept, so this fails for the §6
  disjointness diagnostic (R8-2, R9-1);
  `ptr.offset.unsafe` with a different result pointee (M8D-5); a null-pointee
  `ptr.offset.unsafe` rejected with a diagnostic and no crash (R53-1); `field.addr(param_a, f)` vs `field.addr(param_b,
  f)` rejected; insertvalue/aggregate.make/fatref.store killing an enum key; a
  constant-count `memcpy` between the tag read and `cond_br`, then payload rejected
  (F1/R5-1); a make, constant-count `memcpy` over the key, then payload without a
  fresh guard rejected (R5-1); a constant-count `memcpy` whose source aliases the
  destination rejected; `mem*`
  count 0 writes nothing (a following enum payload still verifies) and count overflow
  (`0x8000...0`) kills all keys of the root without wrapping (M8D-10, F2); overlapping
  `memcpy` rejected while the identical `memmove` is accepted; a zero-count `memcpy`
  accepted; a dynamic-count `memcpy` rejected by the non-overlap check, not by a
  payload diagnostic (M8D-11, N-1); `field.addr`/`insertvalue`/`aggregate.make` on an
  `is_enum` base rejected (N-4a); a store through an aliasing symbolic root between
  the tag read and the `cond_br` on a never-written external enum rejected (N-3).

Regression: C1 shapes, M2 entry definition, descriptor loop, full gate; total-layout
robustness (`*never` `ptr.offset.unsafe`, `store(*never)` and a `never` struct field
neither crash nor wrap; zero-size never ranges write nothing; empty struct layout is
{0,1} and `aggregate.make` on `*Empty` verifies; R8-1, R9-2).

## 8. Scope and limits

- An `element.addr` base that came from `fatref.data`/`slice.element.addr` is bound to the
  originating carrier: its bounds proof must name that carrier and its length. The origin
  propagates through `element.addr`, `ptr.qualify`, `ref.to.raw` and `ptr.offset.unsafe`, so
  chained projections stay bound; the offset amount itself is not bounded by this IR. The
  origin also flows through `field.addr`, `select` and phis; when their sources disagree the
  origin is ambiguous and `element.addr` rejects it (conservative, documented false reject).
- Fat-reference **parameters and phis have no carrier identity** in this IR: no producer
  instruction names their carrier, so `fatref.data`, `fatref.length` and
  `slice.element.addr` are rejected on them. Lowering must derive these projections from a
  `fatref.make`/`fatref.load`/`slice.from.array`/`string.literal` value.
- **Null-pointee pointer values are unrepresentable.** The verifier's result-type check
  rejects any value declared with a null pointee, so the operand-pointee requirement on
  `ptr.reinterpret.unsafe` and `ptr.qualify` is defence in depth.
- No source syntax or semantic change; no spec edit; v2.1 remains read-only.
- Conservative rejects retained: enum fields copied inside a struct (no variant
  propagation for non-enum copies); reinterpret-derived tag reads; slice element
  provenance; non-constant mem counts (a dynamic-count `memcpy` is rejected; a
  dynamic `memset`/`memmove` is accepted and kills the root's keys); pointer-typed
  `extractvalue` results are wild roots (a value, not a place; M8D-12 option a); a
  payload through any pointer whose provenance is not the proven key.
- False rejects created by the new rules, all documented and accepted: (a) an
  `aggregate.copy/move` or `memcpy` whose operand range is unknown (load/phi/select/
  call, `int.to.ptr.unsafe`, `enum.payload`, reinterpret- or dynamic-offset-derived),
  or whose roots are different symbolic values, or one symbolic and one non-symbolic
  root (e.g. `memcpy(stack.addr S, param p, 8)`), is rejected because disjointness
  cannot be proven (03:214; 03:215 for unsafe-derived only). Accepted only for two
  distinct non-symbolic roots or one same-symbolic root with known disjoint offsets;
  a count-0 `memcpy` stays accepted (R5-2, R52-1);
  (b) `extractvalue` on an `is_enum` base is rejected (F4); (c) a zero-size
  `aggregate.copy` is rejected (F2).
- Descriptor state is a forward dataflow over the CFG; a slot first stored in a loop
  body and loaded in the loop header is always rejected because the header's incoming
  state is intersected with the back edge. Accepted and documented (conservative).
- `aggregate.make`/`insertvalue` over an aggregate that contains a fat reference kill
  the affected descriptor range without validating the descriptor content; the killed
  range is the conservative answer for an unknown byte write. Pinned by
  `descriptor`/`insertvalue` fixtures.
- The enum layout `addOverflow`/alignment guards are defensive: all typed field sizes
  are bounded by the fixed type set, so the overflow path is unreachable in M8 and has
  no fixture (comment in the code marks it defensive).
- Join preference is not directly observable: a joined cell that disagrees across
  predecessors loses its origin, and `enum.payload` then fails the guard-location match
  before the definite-variant check. The merge fixtures pin this behavior for both
  differing variants and Definite/NotWritten merges.
- `char.icmp` predicate validation in the typed pass is shadowed by the effect-catalogue
  pass for the opcode smoke function; a minimal function pins the `char.icmp`
  diagnostic instead.
- Extents follow the owner's hybrid model (`reports/m8/OWNER_DECISION_EXTENTS.md`):
  `element.addr` on a carrier origin must name the same carrier and use the carrier length as its
  proof length; stack objects and declared globals are bounded by their object sizes; origins
  propagate through projections, `select` and phis, and disagreeing origins are rejected.
  `slice.from.array`/`string.literal` keep the fat-reference pair, but the source object's size
  for `slice.from.array` remains a lowering obligation because typed IR has no array type or
  allocation-size table. Unknown/foreign provenance is never promoted to a verified extent.
  Only `ptr.reinterpret.unsafe` may change a pointee type; `ptr.qualify`/`ref.to.raw` preserve it.
- Unknown calls kill all proofs (spec 03:207); no call summaries in M8.
- `stack.addr` allocation identity and `global.addr` symbol identity are producer
  invariants (section 1.6); a same-object/two-id or one-symbol/two-token producer is a
  producer bug, not an accepted input. TRACEABILITY records that the verifier cannot
  check either (F5).
- `global.addr` has no symbol table in this IR slice: its single operand value id is the
  usable identity token. A pointer-valued token is a producer error the verifier cannot
  distinguish from a symbol token; documented as a modeling limitation (R3-5).
- `ptr.offset.unsafe` tolerates U8/U32/I32 deltas in addition to `isize`; unsigned widths
  are zero-extended, I32 and 64-bit values sign-extended. This is a deliberate deviation
  pinned by narrow-offset tests (R3-6).
- All findings from `REVIEW_DESIGN.md`, `REVIEW_DESIGN_ROUND_2.md`
  (M8D-1..M8D-14) and `REVIEW_DESIGN_ROUND_3.md` (N-1..N-4) and the round-4
  findings F1..F6 are addressed in sections 1-7; no owner question is deferred. The tag-equality/success-`
  edge branch is the 03:62 "verifier-checked proof token" branch; `SCOPE.md:524`'s
  matching-make wording is read through 03:62 (M8D-14, no SCOPE edit).

## 9. Staged plan

1. Model additions (`is_enum`, `allocation`) and layout/provenance unit probes.
2. Verifier requires: enum opcodes gate, `ptr.offset.unsafe` pointee equality,
   `stack.addr` allocation presence.
3. Two-pass integration; enum definite-state dataflow; delete C2 heuristics; wire
   payload.
4. Replace aggregate and `memcpy` alias heuristics; access-range kill set.
5. Add positive/negative tests; run targeted tests, then the full gate.
6. Fresh review; revise until PASS; commit M8 only.

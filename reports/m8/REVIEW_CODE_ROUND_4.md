I'll start by verifying the frozen artifact and reading the review request.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 4  MINOR: 2
FINDINGS: C1, M1, M2, M3, M4, m1, m2
EVIDENCE: `reports/m8/M8.diff` (sha256 `3abb7144…517c`), `reports/m8/checks.tsv`, `reports/m8/test_counts.tsv`, `reports/m8/logs/`, scratch probes in `/home/debianuser` (no repo writes)

## Round-3 disposition
- **R3-1 — PARTIAL (m1).** `sha256sum reports/m8/M8.diff` matches `3abb7144…517c`; `git diff --cached | sha256sum` also matches; source mtimes 20:18–21:01 precede checks/logs 21:20. But `git diff HEAD` is **not** empty (all M8 staged), and `git diff` shows `reports/m8/M8.diff.sha256` still staged with the old `420ac8e8…` hash. `reports/m8/M8.diff` is ignored via `.git/info/exclude:28`.
- **R3-2 — PASS.** `enum_i32_offset` (`tests/unit/ssa_ir_test.cpp:1065`) uses tag constant 1 and asserts `"lacks a definite matching variant"`; `enum_u8_offset` (`:928`) pins U8. Mutation A (I32 zero-extend) aborts at `tests/unit/ssa_ir_test.cpp:99`; mutation B (U8 sign-extend) aborts at `:111`, both exit 134.
- **R3-3 — NOT FIXED (M2).** Catalogue remains vacuous; most design-§7 rows are absent.
- **R3-4 — PASS.** `expectedEffects` returns `None` for Pointer/Unit `extractvalue` (`src/ssa/typed.cpp:95-100`); Unit and pointer fixtures exist. Scalar extract with `None` has no explicit fixture (covered by M2).
- **R3-5/R3-6 — PASS as modeling limits.** Documented in `reports/m8/BLOCKER_DESIGN.md` §8; 64-bit offsets are sign-extended.
- **R3-7 — NOT FIXED (M1).** Disabling `AggregateCopy/Move` transfer still passes 19/19.

## Findings

### C1 — CRITICAL — Descriptor-slot state is unsound
**Files:** `src/ssa/typed.cpp:1047-1052`, `:1078-1083`, `:1003-1016`, `:1644-1668`; `include/langc/ssa/typed_ir.h:271-275`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:126,128`; `:109,113,114`; `:214`
**Evidence/counterexample:** A scratch probe of the frozen tree, adding this valid-looking IR, exits 0 with `AGGCLOBBER_ACCEPTED`:
- `field = field.addr(h, 0)` where `h: ptr<Holder>`, `Holder = {FatRef}`.
- `fatref.store(field, data, len)` carrier 1.
- `made = fatref.make(data, len)` carrier 0; `aggregate.make(h, made)`.
- `fatref.load(field)` carrier 1.

`aggregate.make` is `WriteMemory` (`src/ssa/typed.cpp:108-117`) but the descriptor state is cleared only for `Store`, `Memcpy`, `Memmove`, `Memset`, and calls. The load therefore reads the carrier-1 metadata over bytes written by carrier 0. The same hole exists for `enum.make`, `insertvalue`, `aggregate.copy`, and `aggregate.move`.

Two further holes in the same model:
- Slots are keyed by the **SSA value id** of the pointer (`descriptor_slot` at `:1003`), not by provenance range. `fatref.store(d1,c1)`, then `fatref.store(d2,c2)`, then `fatref.load(d1,c1)` is accepted; if `d1`/`d2` are two raw descriptor parameters that alias at runtime, the load sees carrier-2 bytes with carrier-1 metadata. `FatrefStore` erases only the same `slot_high` (`:1658-1666`). This contradicts `03:214` (“unknown pointers may alias”) and `03:128`.
- `copy_transfer`, `source_carrier`, and `destination_carrier` are declared (`include/langc/ssa/typed_ir.h:271-275`) but never read. A move-mode `fatref.store` does not invalidate the source slot, contrary to `03:128` (“Moving an exclusive fat reference … invalidates the source slot”). No 8-byte alignment check exists for `fatref.load/store` (`03:124`).

**Correction:** Replace the value-id set with a must-analysis over descriptor ranges `(provenance root, offset, 16)`:
1. On any `WriteMemory` instruction other than `FatrefStore`, kill every descriptor range overlapping the written range; an unknown/whole/dynamic range kills all.
2. On `FatrefStore`, validate `copy_transfer`/source/destination carrier; copy mode keeps the source and installs the destination; move mode installs the destination and kills the source.
3. On unknown provenance, kill all; on known provenance, reject misalignment (`offset % 8 != 0`).
4. At joins, intersect ranges; absent in any predecessor means uninitialized.

**Acceptance:** `descriptor_aggregate_clobber` (above) throws `"SSA fatref.load malformed, uninitialized, or type-mismatched descriptor"`; `insertvalue`/`enum.make`/`aggregate.move` variants throw; two-param alias probe throws; move-store then source load throws; copy-store then source and destination loads verify; unaligned slot throws; existing fatref tests still pass.

### M1 — MAJOR — R3-7 transfer is still not pinned
**Files:** `tests/unit/ssa_ir_test.cpp:871-894` (`enum_copy`), `:1130-1165` (`enum_move`); `src/ssa/provenance.cpp:511-549`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:110-111`
**Evidence:** Both fixtures perform `tag_and_compare(..., destination, 0)` **after** the copy/move. The guard edge therefore sets the destination key `Definite` directly; the transfer code is not needed. Mutation C disabled the transfer block (`if (false && (inst.opcode == AggregateCopy || AggregateMove))`) and `langc_ssa_ir_tests` still exited 0, 19/19 passed.
**Correction:** Read the tag on the **source** before transfer, then payload on the destination without any destination tag read:
`make(src,v0) → tag_and_compare(src,0) → AggregateCopy/Move(dst,src) → EnumPayload(dst,0)`.
**Acceptance:** With the transfer block disabled, this fixture must fail with `"lacks a definite matching variant"`; restored, it must verify.

### M2 — MAJOR — R3-3 catalogue is vacuous; design-§7 matrix largely missing
**Files:** `tests/unit/ssa_ir_test.cpp:490-611`, `:107-113`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:109-135,207`; design §7 `reports/m8/BLOCKER_DESIGN.md:351-424`
**Evidence:** `testRemainingOpcodeFamilies` emits `PtrReinterpretUnsafe` with `Effect::MayTrap` (`:533-534`) although `expectedEffects` is `None`; verification throws there. All later opcodes are never exercised; the final `assert(threw)` (`:601`) passes for the wrong reason; the `CharIcmp Oeq` negative (`:609`) is also masked. `expectThrow` still carries the smoke-only comment (`:107-113`). Most required §7 rows are absent: loop-body/branch-both-`v0`, guard-block make, write in guard block after compare, tag through `field.addr` of a symbolic param, external enum after aliasing store, fresh tag after `aggregate.move` of a containing struct, P4 stale/reversed/back-edge/merge, loop clobber, sibling path, same-block store, cross-type make, copy/move unknown source, unreachable payload, second symbolic pointer, equal-size other enum type, Holder/N4B-2, most M1 disjointness rows, count-0/overflow/dynamic mem diagnostics, and the required descriptor loop. The 9×19/19 evidence is real but does not cover these paths.
**Correction:** Split the catalogue into per-opcode valid fixtures with exact effects; remove `assert(threw)`; add the §7 matrix with specific message assertions and traceability rows.
**Acceptance:** Every catalogue opcode has a fixture that actually verifies; removing any check causes a named test failure; every §7 row maps to a test; no fixture passes solely because an earlier malformed instruction threw.

### M3 — MAJOR — `memcpy`/`memmove`/`memset` accept aggregates containing a FatRef
**File:** `src/ssa/typed.cpp:1432-1449`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:128`
**Evidence:** The check rejects only an exact `pointee->kind == FatRef`. `Holder = {FatRef}` is an `Aggregate`, so `memcpy(dst, src, 16)` is accepted. The descriptor state is cleared afterwards, but the byte-copy itself—a copy of a live descriptor without preserving metadata—is not rejected, contrary to `03:128`. `AggregateMove`/`AggregateMake`/`EnumMake`/`InsertValue` likewise do not recursively reject FatRef fields.
**Correction:** Add a recursive `containsFatRef(const Type&)` for `Memcpy`/`Memmove` (both pointees) and `Memset` (destination); reject any aggregate containing `FatRef`, or require an explicit metadata-preserving operation.
**Acceptance:** A `Holder{FatRef}` `memcpy`/`memmove`/`memset` fixture throws `"copies/writes a live descriptor"`; scalar and FatRef-free aggregate memcpy/memset still verify; existing fatref tests pass.

### M4 — MAJOR — `call.indirect`/`fn.addr` operand and signature shape unchecked
**Files:** `src/ssa/typed.cpp:1450-1455`, `:1404-1406`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:134`
**Evidence:** `CallDirect`/`CallIndirect` check only `results.size() <= 1` and a first-class result type. There is no check that `CallIndirect` operand 0 is a `Function` type, no argument count/type check against its `parameters`, and no result-type check against its `result`; `FnAddr` only requires a Function result. A `call.indirect` with an `i32` callee operand, or arbitrary arguments, is accepted with the conservative effect summary. The source frontend is sema-checked, but synthetic typed IR is not.
**Correction:** For `CallIndirect`, require operand 0 kind `Function`; require exactly `parameters.size()` arguments with matching types; require the declared result type to match (`Unit` for no result, or the appropriate sret/aggregate form). For `CallDirect`, require a non-empty `callee` and validate against a function signature table; `FnAddr` must produce a matching signature. If direct-call signatures are unavailable at function scope, reject unverifiable direct calls rather than accepting arbitrary operands.
**Acceptance:** Malformed indirect/direct call fixtures throw; a valid indirect call through `fn(i32)->i32` verifies; source call tests still pass.

### m1 — MINOR — Frozen evidence snapshot is internally inconsistent
**Files:** `reports/m8/M8.diff.sha256:1`, `.git/info/exclude:28`
**Evidence:** The frozen `M8.diff` contains `reports/m8/M8.diff.sha256` with the old hash `420ac8e8…` while the worktree file has `3abb7144…`; the index still has the old file. `git diff HEAD` is not empty, and `reports/m8/M8.diff` is ignored, so a clean clone/commit will not carry the reviewed artifact.
**Correction:** Re-stage the regenerated `M8.diff.sha256` (and force-add/store `M8.diff` if it must be committed); regenerate the diff after all edits; commit or clearly record the staged base.
**Acceptance:** `sha256sum -c reports/m8/M8.diff.sha256` passes; `git diff HEAD` is empty for the reviewed source tree; the ledger hash and the artifact hash agree.

### m2 — MINOR — `slice.from.array` / `string.literal` shape checks are too weak
**File:** `src/ssa/typed.cpp:1683-1699`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:124-125`
**Evidence:** Both accept `operands.size() >= 2` plus a carrier lookup; they do not require exact operand counts, operand 1 `usize`, or that the carrier’s data/length match the operands. A synthetic `slice.from.array(ptr, i32)` or a `string.literal` with arbitrary operands is accepted. No slice/string tests exist.
**Correction:** Require exact operand counts and types; for `slice.from.array`, operand 0 pointer, operand 1 `usize` constant, carrier data/length equal to operands 0/1 and element/mutability matching; for `string.literal`, data pointer and `usize` length matching the carrier.
**Acceptance:** Malformed slice/string fixtures throw; valid fixtures verify; the new tests are part of the 19/19 set.

## Evidence summary
- Frozen source diff hash matches; checks/logs postdate the source edits. The failure is evidence bookkeeping (m1), not a stale source tree.
- All 9 configurations report 19/19, exit 0; the suite is insufficient for the design §7 matrix (M2).
- R3-2 mutations both fail as required. R3-7 transfer mutation still passes (M1).
- Descriptor clobber probe accepted (C1); scratch build/test only, no repository changes.
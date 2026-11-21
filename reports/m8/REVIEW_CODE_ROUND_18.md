**MILESTONE: M8**
**VERDICT: NEEDS_CHANGES**
**CRITICAL: 0  MAJOR: 3  MINOR: 2**
**FINDINGS:** M8-R18-1 `src/ssa/typed.cpp:955-977`; M8-R18-2 `src/ssa/typed.cpp:1038`, `:1059-1061`; M8-R18-3 `src/ssa/typed.cpp:1182-1186`, `:1104-1108`; M8-R18-4 `src/ssa/typed.cpp:1182-1186`; M8-R18-5 tests/evidence gap.
**EVIDENCE:** `reports/m8/M8.diff` sha256 verified `38d6e34c8f2535c03414a14040f16f5fd5ed143ae4201eee801c664f1e65a1cb`; `reports/m8/checks.tsv` 78 PASS/0 FAIL; `reports/m8/test_counts.tsv` 9 configs × 19/19; independent probes/mutations against `build/debug` and `build/asan-ubsan` (commands/outputs below).

---

## MAJOR

### M8-R18-1 — Merged origins keep the first arm's offset/offset_known; extent becomes order-dependent and unsound
**File:** `src/ssa/typed.cpp:955-977` (`assign` lambda). When `existing.kind == origin.kind && existing.id == origin.id`, only `unknown` is merged; `offset` and `offset_known` are never compared. The later `pointer_origin` value therefore depends on operand order in `select`/`phi`, and a proof can be accepted for an arm that is out of bounds.

**Probes** (same IR, only `select` arm order differs):
```
order_known[base,off]      ACCEPT
order_known[off,base]      THROW : SSA element address extent length mismatch
```
`base` = `stack.addr ptr<i32>` (alloc 4, offset 0), `off` = `ptr.offset.unsafe(base, iconst 1)` (offset 4); both Stack, same allocation. Base-first keeps offset 0 → extent 1 → claim 1 accepted; the runtime may select `base+4`, so the accepted proof length 1 is false.

```
order_uk_delta[base,off]     ACCEPT
order_uk_delta[off,base]     THROW : SSA element address offset is not statically known
global_two_offsets_claim2    ACCEPT   (field.addr(g,0) vs field.addr(g,1), claim 2)
```
`global_two_offsets` accepts claim 2 although the offset-4 arm has only one element remaining. `select` and `phi` share this `assign` path.

**Spec/model:** `spec/.../03_IR_AND_OPTIMIZATION_SPEC.md:120` (element.addr proof must match), `03...:215` ("provenance is not guessed"); owner option 3 invariant "the proof length is a constant equal to the extent in elements; ambiguous origins never verify" (`reports/m8/OWNER_DECISION_EXTENTS.md:1-22`).

**Correction:** in the same-kind/id merge, when both offsets are known and differ → set `ambiguous`; when either `offset_known` is false → clear `offset_known` (or mark ambiguous). The existing unknown-merge behavior must stay.

**Acceptance:** `order_known` and `order_uk_delta` throw in **both** orders (same diagnostic); `global_two_offsets_claim2` throws ambiguous; add select/phi fixtures for known-vs-known and known-vs-unknown-delta; reverting the merge fix must fail those fixtures (mutation evidence).

### M8-R18-2 — Provenance pass still dereferences unchecked operand pointees (SEGV); R17-3 incomplete and R53-1 regressed
**File:** `src/ssa/typed.cpp:1038` (`FieldAddr`): `const Type& aggregate = *type_of(inst.operands[0]).pointee;` and `:1059-1061` (`PtrOffsetUnsafe`): `*type_of(inst.operands[0]).pointee`. Neither checks `kind == Pointer` or `pointee != nullptr`. The provenance block runs before the shape switch (`:1287+`), so malformed IR crashes instead of being rejected.

**Probes:**
- `crash_field` (stack.addr declared `i32`, then field.addr on that value): SEGV rc=139; UBSan `src/ssa/typed.cpp:1038:49: runtime error: reference binding to null pointer of type 'const Type'`.
- `crash_ptroffset` (same malformed i32 stack.addr, then `ptr.offset.unsafe`): SEGV; UBSan `src/ssa/typed.cpp:1059:47: runtime error: reference binding to null pointer of type 'const Type'`.
- Null-pointee operand (value type `Pointer` with `pointee=nullptr` from `stack.addr`, then `ptr.offset.unsafe`): SEGV rc=139, `typed.cpp:1059` UBSan report. This is exactly the R53-1 regression: `reports/m8/BLOCKER_DESIGN.md:44-49` and `:411-412` require null-pointee `ptr.offset.unsafe` to be "rejected, not dereferenced (R53-1)".

The `element_addr_bad_type` fixture only covers the ElementAddr **result** type guard at `:1162`; it does not exercise these two operand paths. `reports/m8/FIXES_CODE_ROUND_18.md`'s claim that "offset propagation guards the same shape" is not borne out.

**Spec:** `03...:106` (reinterpret has no proof), `:120`; design `BLOCKER_DESIGN.md:44-49`, `:411-412`; M8 requires deterministic verifier rejection, not a crash.

**Correction:** before dereferencing, check `type.kind == Pointer && type.pointee`; otherwise set `offset_known=false` and `break` out of the offset step (the later shape rules then emit `... malformed`). Alternatively move the shape rules ahead of the provenance block.

**Acceptance:** all three probes throw a `field address malformed` / `ptr offset malformed` diagnostic with no SEGV under ASAN+UBSAN; add fixtures combining a known origin with a non-pointer and a null-pointee operand; mutating the guard back to an unguarded deref reddens them.

### M8-R18-3 — Stack extent `nullopt` is silently accepted; out-of-bounds stack pointer passes with a bogus proof
**File:** `src/ssa/typed.cpp:1182-1186` computes `extent = extent_elements(layoutOf(placed), element, origin.offset)`, and the subsequent `if (extent) { require(constant_length(...) == extent, ...) }` (the extent guard) is skipped when the lambda returns `nullopt`. `extent_elements` (`:1104-1108`) returns `nullopt` when `offset > object.size` or the remainder is non-divisible, so a statically out-of-object stack pointer is **accepted unchecked**.

**Probe:** `stack_oob_offset2`: `stack.addr ptr<i32>` alloc 4, `ptr.offset.unsafe(base, usize iconst 2)` (offset 8), `element.addr` index 0, proof length 1 → **ACCEPT**. Control `stack_plain_claim2` (offset 0, claim 2) → `SSA element address extent length mismatch`. The accepted IR reads an `i32` at `stack+8`, outside the 4-byte object.

**Spec/model:** `03...:120`; owner option 3 point 1 (extent from `StackAddr` allocation type layout) and invariant "proof length ... equal to the extent"; `BLOCKER_DESIGN.md` §8.

**Correction:** for Stack (and Global) known origins, require a concrete extent — `require(extent, "SSA element address extent is not statically bounded")` instead of `if (extent)`. Keep the unknown/carrier early-outs as they are.

**Acceptance:** `stack_oob_offset2` throws; offset exactly `object.size` (extent 0) and claim 0 are handled deliberately/documented; add the OOB fixture; the existing `zero_size_element`/`global_too_small` tests still pass.

## MINOR

### M8-R18-4 — Stack extent root is the result pointee, not the StackAddr allocation object; valid stack field projection is falsely rejected
**File:** `src/ssa/typed.cpp:1182-1186`: `extent_elements(layoutOf(placed), element, origin.offset)` uses `placed = *inst.type->pointee` (the **field** type) as the object size while subtracting an offset measured from the **root stack allocation**.

**Probe:** `stack_field_claim1`: `stack.addr ptr<Holder{i32,i32}>` alloc 4 (8 bytes), `field.addr(1)` → `ptr<i32>` (offset 4), `element.addr` claim 1 → **THROW** `SSA element address extent length mismatch`. The identical global case (`global_field_claim1`, symbol size 8) → ACCEPT. The StackAddr allocation type (`ptr<Holder>`) is the object the owner model says to use; the fix report's "stack element.addr remains one element by the type rule" ignores `origin.offset`.

**Spec/model:** `reports/m8/OWNER_DECISION_EXTENTS.md:1-22` point 1; `BLOCKER_DESIGN.md` §8 (conservative false rejects must be documented — this one is not justified).

**Correction:** derive the Stack object layout from the producing `StackAddr` allocation's pointee (the origin value), and use `placed` only for the element layout. Equivalent: compute `object.size` from the allocation type and divide by `layoutOf(placed).size`.

**Acceptance:** `stack_field_claim1` ACCEPTs; the same field with claim 2 throws; OOB still throws after M8-R18-3; add the stack-field fixture.

### M8-R18-5 — Tests/evidence do not cover the remaining paths
**File:** `tests/unit/ssa_ir_test.cpp:3344-3610`; `reports/m8/checks.tsv`; `reports/m8/FIXES_CODE_ROUND_18.md`.

The 78 checks and 9×19/19 suite are green and current (sources `19:30/19:50`, logs `20:10`), and M1/M2 mutations in my scratch harness prove the ambiguity and unknown fixtures are load-bearing. However, there is no fixture for: merged known offsets, merged offset-known + offset-unknown, stack OOB offsets, stack field offsets, or `FieldAddr`/`PtrOffsetUnsafe` malformed operands. The fix report's seven-check mutation list does not include these paths, so `element_addr_bad_type` plus the existing suite cannot detect M8-R18-1..4.

**Correction:** add the fixtures listed in the acceptance checks above and rerun `reports/m8/run_checks.sh`; record the mutation evidence (guard reverted → suite red) under `reports/m8/logs/` (the implementer owns the write).

**Acceptance:** each new fixture fails when the corresponding fix is reverted and passes on the fixed tree; checks.tsv and test_counts.tsv updated; no regression in the 78 checks.

---

## Verified positives
- Frozen diff hash matches; base `36e4df34f662`; no scope expansion (typed SSA/verifier only, synthetic IR fixtures).
- R17-1 fixed: `unknown_second_merge` and my `unknown_second` probe ACCEPT; `unknown` survives a second same-kind merge.
- R17-2 fixed for the tested shapes: ambiguity requires throw (M1 mutation reddens the suite).
- R17-5 global side fixed: `global_field_claim1` ACCEPT, `global_field_offset` claim 2 rejected; `global_ptr_offset` too-small rejected; `global_size_not_multiple` non-divisible rejected with the corrected message.
- R17-4 unknown paths exercised: carrier (`unknown_carrier_extent`), global (`unknown_global_extent`), no-origin (`element_addr_no_origin_extent`), stack+param (`select_stack_param_extent`) all ACCEPT; `ptr.reinterpret.unsafe` accepts unchecked per owner decision point 5 (my `stack_nonmul_reint`, `stack_reint_bigger`, `global_u8_1_reint_i32_claim1` probes), so those acceptances are model-consistent, not defects.
- Verifier diagnostics deterministic for the tested malformed cases; no other unchecked pointee deref found in the provenance block besides `:1038`/`:1059-1061` (`:1054-1057` guards the ElementAddr result type).

Scratch probes were built under `/dev/shm` (wiped between tool calls); no repository files were written or modified.
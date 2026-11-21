I'll start by reading the required documents.## MILESTONE: M8 (design review, round 3)
**VERDICT: NEEDS_CHANGES**
CRITICAL: 0  MAJOR: 2  MINOR: 3
FINDINGS: M8D-12 (re-open), N-1, N-2, N-3, N-4
EVIDENCE: `reports/m8/BLOCKER_DESIGN.md` §§1–9, `src/ssa/typed.cpp:541,1387-1391,1418-1428,1495-1520,1571-1598,1598-1606`, `tests/unit/ssa_ir_test.cpp:477-596`, `01_LANGUAGE_SPEC.md:459`, `03_IR_AND_OPTIMIZATION_SPEC.md:62,68,114,131,207,211`

Fourteen of the sixteen prior findings are genuinely closed (restatements rejected: each was checked against a concrete shape). Two are not, and both are in the same area the rest of the revision gets right — range disjointness — because one new "range" is not an address.

---

### MAJOR — M8D-12 re-opened: the `extractvalue` provenance clause is either unreachable or unsound, and its §7 positive test cannot be written

`reports/m8/BLOCKER_DESIGN.md:99-101`: "`extractvalue(base,f)`: the same field-address rule as `field.addr` **when the result is a pointer to an aggregate subobject**; a scalar result has no provenance (03:114, M8D-12)."
`reports/m8/BLOCKER_DESIGN.md:330`: "an external enum reached through an `extractvalue` pointer plus a fresh tag read accepted (M8D-12)."

Two readings, both broken:

1. **Literal reading → dead rule.** In the current model `extractvalue`'s result type must *equal* the field type: `src/ssa/typed.cpp:1571-1598` requires `sameType(*inst.type, fields[field_index])`. "Result is a pointer to an aggregate subobject" would need result `*mut E` with field `E`; that fails the require, so the condition can never hold. The rule contributes nothing and §7:330's positive test cannot pass (03:114 allows the form; the C++ require does not — and neither §1 nor §6 lists an `extractvalue` typing change).
2. **Naive reading ("any pointer-typed result") → false accept / type confusion.** A pointer-typed field is a *loaded pointer value*, not a place. Believing it is `base + structFieldOffset(f)` grants a bogus disjointness. Concrete shape I checked:

```
E     = enum { V0(i64), V1(i64) }      // tag@0, payloadOffset 8, size 16
Holder= struct { e: E /*@0*/, pad: i64 /*@16*/, p: *mut E /*@24*/ }   // size 32
P : *mut Holder            (parameter)      ep = field.addr(P,0)  -> key K=(Sym(P),0,16)
q = extractvalue(P,2)                        // runtime q == &P->e  (P+0)
A: t = enum.tag(ep); eq = icmp.eq t, 0; enum.make(q,E,1); cond_br(eq,B,C)
B: pay = enum.payload(ep,E,0); v = load(pay)
```
Verifier: written range for the make is `(Sym(P),24,16)`; `K=[0,16)` → no intersection, key not killed; scan finds no aliasing write → edge `A→B` refined to `Definite{0,E}`; `IN[B]` has one predecessor → **payload accepted**. Runtime: the make writes tag `1` at `P+0`, so `B` reads variant 0's payload bytes from a variant-1 value.

Required correction (scope-clean, no owner decision): one of
- (a) drop the clause, keep `extractvalue` fully wild (fresh `Symbolic` root) and move M8D-12 into §8's conservative limits, deleting the §7:330 positive; or
- (b) if a subobject-pointer form is really wanted, *specify the typing* — `inst.type == pointer(fields[f])` and `fields[f]` a non-scalar aggregate — and state that a *pointer-typed field* (a loaded value) still takes the fresh wild root. Option (b) is a model/typing change: if chosen it must be routed as an owner decision (`AGENTS.md` "semantic changes"), not slipped in.

Acceptance: negative fixture = the `Holder` shape above (`extractvalue` of a `*mut E` field, make through it, guard on `field.addr(P,0)`) → REJECTED; positive fixture = `extractvalue` of an *aggregate* field (`*mut E` per (b)) → ACCEPTED only if (b) was specified; `tests/unit/ssa_ir_test.cpp` proves both. Note this is the *only* place in §3/§4 where a "range" is not an address — see the soundness answer to (a)/(c) below.

### MAJOR — N-1: `memcpy` non-overlap is specified two ways; §7's dynamic-count probe cannot exist

`reports/m8/BLOCKER_DESIGN.md:306-307` (§6): "`AggregateCopy/Move` and `memcpy` reject unless the destination and source access ranges are disjoint by section 3." `:370` (§8): "Conservative rejects retained: … non-constant mem counts …". But `:358` (§7): "insertvalue/aggregate.make/fatref.store/**dynamic-count memcpy killing an enum key**", and `:152-161` (§4) gives `mem*` a "dynamic ⇒ kill every key of the root" rule that only has meaning if such a `memcpy` is *accepted*.

Under §3, a dynamic count makes the range `known=false` ⇒ may alias ⇒ §6 rejects. So the §4 dynamic-count kill rule is unreachable dead code and the §7 probe cannot be written (a later payload rejection is indistinguishable from the `memcpy` rejection). This is an internal contradiction between normative sections plus an unimplementable acceptance test, not a soundness hole (03:68 is satisfied by rejecting).

Required correction: keep the §6 reject (spec-conforming), (i) delete or reword §4:158-161's dynamic-count sentence to "unreachable: §6 rejects first", (ii) delete the §7:358 dynamic-count `memcpy` probe or restate it as `memcpy(dst,src,dyn)` → REJECTED, (iii) keep the constant-count probes and add the count-0 carve-out (a known 0-byte copy cannot overlap ⇒ accepted), (iv) list non-constant `memcpy` counts in §8 as a *reject*, not a kill.

Acceptance: `memcpy(p,p,8)` REJECTED; `memmove(p,p,8)` ACCEPTED; `memcpy(dst,src,0)` ACCEPTED; `memcpy(dst,src,argc)` REJECTED with the non-overlap diagnostic (not a payload diagnostic).

### MINOR — N-2: §1.3 "the addressed aggregate type" is ambiguous and decides a listed positive test

`reports/m8/BLOCKER_DESIGN.md:30-33` rejects `field.addr`/`insertvalue`/`aggregate.make`/`extractvalue` "when the addressed aggregate type has `is_enum=true`", while `:328-330` lists "`enum.make` through `field.addr` of a symbolic parameter struct" as accepted. The two readings ("the base pointer's pointee" vs "the field's aggregate type") give opposite verdicts for `field.addr(s,0)` where field 0 *is* an enum. Only the first reading is intended (`src/ssa/typed.cpp:1353-1365` types the result as the field, so the second would forbid `*mut E` entirely and kill the positive).

Required correction: say "the base pointer's pointee is_enum"; keep the parenthetical "`field.addr` remains valid for structs that contain enum fields"; add the shape to §7. Also tighten §5.1:171 "Keys always come from `operands[0]`" — the copy/move bullet legitimately adds `operands[1]`.
Acceptance: `field.addr(s,0)` on `struct S{e:E}` ACCEPTED; `field.addr(p,0)` on `p:*mut E` REJECTED.

### MINOR — N-3: the §5.4 fast path states a rule that contradicts its own paragraph, and skips the scan for a state that is only safe by an unstated invariant

`reports/m8/BLOCKER_DESIGN.md:256-263`: ":256 dirty ⇒ 'leave `OUT[B]` unchanged and do not refine'; :260-263 zero-scan fast path: `NotWritten` is clean *by definition* and `Definite{v,E}` stands." Implemented in that order, a dirty `NotWritten` cell would be refined without a scan. It happens to be unreachable *today* only because §5.2 step 2 turns any aliasing write into `Unknown`. That invariant is nowhere stated, so the next opcode added with a wrong access width silently makes the fast path unsound. (I could not construct a live false accept: aliasing write ⇒ `Unknown`; `enum.make(v)` ⇒ `Definite{v}`; `enum.copy` propagating `v` ⇒ still `v`.)

Required correction: either run the scan unconditionally (it is computed once per guard, not per block — cost stays `O(B*I)` per guard) and use the state only to short-circuit the refinement, or state explicitly "the fast path is sound because §5.2 step 2 maps every aliasing write to `Unknown`/`Definite{w≠v}`, so `NotWritten`+dirty and `Definite{v}`+dirty are unreachable without an `enum.make(v)`".
Acceptance: a fixture with `store` through an aliasing symbolic root between the tag read and the `cond_br` on a never-written external enum is REJECTED (currently rejected only via step 2 — pin it).

### MINOR — N-4: residual evidence gaps in the §7 list

`reports/m8/BLOCKER_DESIGN.md:318-338`: missing shapes I checked by hand and that no listed test covers —
(a) the §1.3 reject set: `field.addr`/`insertvalue`/`aggregate.make` on an `is_enum` type (only `enum.make/tag/payload` and `extractvalue` are listed, `:339`);
(b) the loop-back-to-`read_block` scan exception of `:252-255` (read block is a loop header, back edge `H→R` with `store(e,v1)` in `H`, `cond_br` in a block dominated by `R`) — accepted, and the *only* justification for not scanning `H`;
(c) a unit-payload and a unit-only enum (`enum.payload` produces no result; layout size 4), which exercise `:5.3`'s empty-result path;
(d) `*const E` tag/payload gating.

Acceptance: four fixtures added under the C2 list; (b) must fail if the read-block exception is removed.

---

### Closed (checked against concrete shapes, not restatements)

| Finding | Status | Where / shape checked |
|---|---|---|
| M8D-1 | CLOSED | §1.4 `:33-36`; plain `struct{a:u8,b:u8,c:u64}` with `tag==1` now REJECTED (no `is_enum`), layout never applied |
| M8D-2 | CLOSED | §6 `:289-304`, CMake note `:305`; pass 1 keeps `variant<fields.size()` (`src/ssa/typed.cpp:1542-1560`) and every proof-shape check, so no pass-2 indexer/deref can precede it — `sizeofEnum` iterates, propagation uses `sameType`, 5.3 uses only the key |
| M8D-3 | CLOSED | §3 `:88-97`; `field.addr(param,0)` base keeps `known`, aggregate-parameter enum shape ACCEPTED |
| M8D-4 | CLOSED | §5.4 `:246-259`; `store(x,1); t=tag(e); eq; cond_br; payload(e,0)` ACCEPTED; write between read and `cond_br` REJECTED |
| M8D-5 | CLOSED | §1.5 `:37-40` + `:131` citation; `*mut u64` delta 2 ⇒ byte 16; pointee mismatch REJECTED |
| M8D-6 | CLOSED | §1.2 `:27-30`, TRACEABILITY carries the producer invariant |
| M8D-7 | CLOSED | §5.1 `:171-176` (keys from operands only) |
| M8D-8 | CLOSED | §5.4 `:264-267` (`E` recorded, `E'≠E` rejects) |
| M8D-9 | CLOSED | citations `:12-16` now cite `03:131` for the element count |
| M8D-10 | CLOSED | §4 `:158-161` (end/size overflow ⇒ `known=false`) |
| M8D-11 | CLOSED as written, but see N-1 | §6 `:306` |
| M8D-12 | **OPEN (MAJOR)** | above |
| M8D-13 | CLOSED as a plan | §7 `:318-362`; note `tests/unit/ssa_ir_test.cpp:477-596` still has no enum/aggregate-copy/memcpy positive, so every listed test is new work — residual gaps → N-4 |
| M8D-14 | CLOSED | §8 `:376-379` + `reports/m8/TRACEABILITY.md`; `SCOPE.md:524` read through `03:62`, no scope/spec edit |
| C2-1…C2-8, M1-1…M1-7, S-1, S-2 | CLOSED | round-2 table, spot-rechecked C2-3, C2-6, C2-7, M1-1, M1-7 this round |

### Answers to the specific hunts (2a–2f)

- **(a) same-root disjointness:** sound for the producers listed in §3 *because they are all address producers* — `parameter`, `stack.addr`, `global.addr`, `ref.to.raw`, `ptr.qualify`, `ptr.offset`, `field.addr`, `element.addr` — and their offsets are additive, so "ranges intersect" ⟺ "same bytes" (03:211's distinct-fields/distinct-stack-objects clauses). A root from `load`/`phi`/`select`/`int.to.ptr` is one fixed SSA bit pattern, so two provenance-preserving ops on it cannot denote different objects (the loaded alloca could change later; the *value* cannot). `element.addr` requires a dominating bounds proof with equal `index` and `base_token` (`src/ssa/typed.cpp:876-936`), so no out-of-object element range exists. **Only counterexample class found: `extractvalue` (M8D-12)** — a value masquerading as a place.
- **(b) scan set:** `{W : dominates(read,W) ∧ canReach(W,B)}` is exactly the blocks on a path `read→B` (any other block would give `B` a path not through `read`, contradicting `read` dominating `B`), so the dominance argument holds; the read-block index exception is right because a back edge re-executes the read. Canonical guard-block `enum.make` (before the read) is not scanned → not over-rejected. Fast path: sound today, mis-worded → N-3.
- **(c) tag bytes:** `field.addr` cannot address an `is_enum` base (§1.3), payload lives at ≥ 4, and struct-relative offsets are additive, so any `store`/`enum.make`/`mem*` whose range touches `[0,4)` intersects the key and kills it (constant counts) or the whole root (dynamic counts). The only escape I could build is the `Holder` shape in M8D-12 where the *believed* range (`+24`) is disjoint while the *actual* address is `+0`.
- **(d) `is_enum`/`sameType`/layout:** sound and spec-matching. `01_LANGUAGE_SPEC.md:459` ("32-bit discriminant at offset zero; payload at the next offset satisfying max payload alignment; … rounded to enum alignment. No niche optimization") is exactly §2 `:52-70`. `fields` is `std::vector<Type>` by value, so no by-value cycle can exist; layout recursion terminates; a checked `__int128` sum prevents overflow.
- **(e) two-pass:** CLOSED (M8D-2 above). The `EnumPayload` proof-shape require is complete for pass 1: proof id/variant, `enum_variant`, guard in range, guard block strictly dominates, single predecessor, true edge → B, false edge ≠ B, plus tag-read/`iconst` shape — all expressible without layout or dataflow; key equality (C2-7) moves to pass 2 with `provenance`.
- **(f) misc:** `insertvalue`/`aggregate.make`/`fatref.store` ranges (§4 `:140-152`) are exact; `mem*` overflow closed (§4 `:158-161`); copy/move propagation (§5.2 `:196-208`) is sound because §6 rejects overlap before the offset mapping can be ambiguous. `memcpy` itself → N-1.

### Scope / owner
No silent scope change. M8 stays inside m04810 (IR/model boundary, synthetic fixtures), m06094 (typed payload pointer + proof), m06286 (provenance/alias rules); no `spec/` edit; `SCOPE.md:511-524` and TRACEABILITY carry the M8D-14 note. The M8D-12/N-1 corrections can be made as *restrictions* (no semantic change), so **NEEDS_CHANGES, not OWNER_BLOCKER** — but if the implementer instead relaxes `extractvalue` typing (option b) that becomes an owner decision and must be escalated rather than chosen silently.

### Implementability vs current tree
Everything except M8D-12/N-1 lands cleanly on the staged tree: `Type`/`Instruction` additions are defaulted and additive (`include/langc/ssa/typed_ir.h`), `fromSsa` is scalar-only (`src/ssa/typed.cpp:2318-2331,2378+`), `dominates`/`cfg` are already computed (`:541,601-637`), and the new source slots into `CMakeLists.txt:136-138`. Only `extractvalue` (`:1571-1598`) has no place to put the §3 rule, and `memcpy` (`:1418-1428`) has no disjointness check yet.

Skipped: I ran nothing and did not re-derive the deleted `EnumPayload` heuristics line-by-line (read-only review, no build); risk: the M8D-12 fix choice (documented limit vs `*mut` typing) changes whether §7:330 stays.
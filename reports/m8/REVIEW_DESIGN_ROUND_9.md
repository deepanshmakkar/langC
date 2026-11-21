I'll start by reading the design document and the key references.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: M8D-R9-1 (reopens R8-2), M8D-R9-2
EVIDENCE: `reports/m8/BLOCKER_DESIGN.md` §2/§7 self-check below; `src/ssa/typed.cpp:1453-1466`; `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:455`

## R8-1 — fixed, layout total (one nit)

`reports/m8/BLOCKER_DESIGN.md:39-43`, `:66-82`: `never` is 0/1 as an internal conservative model, explicitly not a language layout; zero-size ranges write nothing and never grant disjointness. Every one of the 15 `Type::Kind`s in `include/langc/ssa/typed_ir.h:20-35` (I32, U8, U32, U64, Usize, Bool, Char, F32, F64, Unit, Never, Pointer, FatRef, Aggregate, Function — no i8/i16/i64 kinds) has an entry. The never choice is spec-consistent: 01:455 gives no language layout, and 0/1 never buys a disjointness claim; `*never` remains a synthetic-only input per 01:423, which the design neither contradicts nor newly blesses. §7:424-426 covers never offset/store/struct field with no crash/wrap. Only gap: the empty-struct base case (M8D-R9-2).

## R8-2 — not fixed; fix inverted the verdict

Positive `BLOCKER_DESIGN.md:394-396`: `memcpy(p, ptr.offset.unsafe(p,2), 8)` = [0,8) vs [16,24) accepted; byte-scaled [2,10) intersects → rejected. Correct and discriminating.

Negative `:405-408`: `{u64,u64}` has field 0 at 0 [0,8) and field 1 at `alignUp(8,8)=8` [8,16), **not byte 16** (§2:71-73; 01:455 declaration order/natural alignment). So `field.addr(P,1)` = [8,16) and `ptr.offset.unsafe(field.addr(P,0),2)` = 0+2·8 = 16 → [16,24): disjoint, §6 disjointness **accepts**. Byte scaling gives src [2,10) vs dst [8,16) → intersects, so the buggy implementation **rejects** — exactly the stated expected outcome. The parenthetical "([2,10) vs [16,24))" also misstates the dst range. Pass 1 accepts all operands (`src/ssa/typed.cpp:1354-1366`, `:1387-1391`, `:1418-1428`; design's additions are non-null pointees, same pointee, non-FatRef, integer count), so nothing else rejects it: the fixture does not fail at all, let alone for disjointness.

## Findings

**M8D-R9-1 — MAJOR (reopens M8D-R8-2)**
- Location: `reports/m8/BLOCKER_DESIGN.md:405-408` (§7 M1 negatives).
- Spec anchor: 03:131, 03:211, 01:455.
- Evidence: arithmetic above — field 1 of `{u64,u64}` is 8, so the two ranges are disjoint; the correct implementation accepts and only the 1-byte-scaled implementation rejects. The round-8 acceptance check ("negative fails for disjointness, not another pass-1 reason") is unmet.
- Correction: use `{u64,u64,u64}` and dst `field.addr(P,2)` (offset 16, [16,24)) vs the same `ptr.offset.unsafe(field.addr(P,0),2)` [16,24): identical → §6 rejects; byte-scaled src [2,10) vs [16,24) → disjoint → accepts. Replace the undefined "parse rule is not `ptr.offset`-safe…" clause with "pass 1 accepts these operands; rejection must come from the §6 disjointness check" (no new pass-1 rule exists).
- Acceptance: with the 3-field fixture the test throws the §6 memcpy-alias diagnostic and passes with scaling by `sizeof`; inserting a 1-byte scaling makes it accepted (test flips), while the positive still flips the other way.

**M8D-R9-2 — MINOR**
- Location: `reports/m8/BLOCKER_DESIGN.md:71-74` (§2 struct rule).
- Spec anchor: 01:455 ("An empty language struct has size 0 and alignment 1").
- Evidence: struct alignment is written as max over fields; with zero fields it is undefined and size rounding divides by it. Reachable: `src/ssa/typed.cpp:1453-1466` allows `aggregate.make` with one operand for a zero-field pointee, and §4:158-162 needs `sizeof(T)`; `aggregate.copy` on `*Empty` likewise. A natural "align = 1" init happens to work, a max-initialized-to-0 does not.
- Correction: add one clause: empty struct → size 0, align 1 (01:455), fields none.
- Acceptance: unit probe `layout(Empty) == {size 0, align 1}`; `aggregate.make` on a `*Empty` destination with one operand verifies without crash/div0.

## No regression

Re-read current §5.4:269-290 (S = `{read_block}` ∪ (Forward∩Backward), scan all, re-entry exempt, N4B-1/2), §6:312-349, §8:428-455, §1.5, §3 extractvalue wild root, §7 fixtures. M8D-12 (Holder shape), N-1 (memmove permitted / dynamic memcpy rejected), N-2 (field.addr base), N-3 (unconditional merge scan), N-4 (unit/unit-only/*const E/loops), F1 (constant-count kills), F2 (zero-size drop; count-0 memcpy accepted; zero-size `aggregate.copy` rejected), F3 (03:65/112/131/62 citations), F4 (enum-base extractvalue rejected), F5 (stack/global producer invariants in `reports/m8/TRACEABILITY.md:24-33`), F6 (icmp eq integer only), R5-1..R5-5, R52-1, R53-1/2 all remain present and consistent; the two §7 edits touch no other rule. Driver `fromSsa` is scalar-only and `tests/unit/ssa_ir_test.cpp:477-595` only asserts `threw` on a malformed catalogue, so the new requires cannot flip it.

Plan remains source/semantics/spec-neutral: no sema/MIR/spec/SCOPE edit; 03:62 token branch is per M8D-14; no owner decision needed, so no `OWNER_BLOCKER`.

Skipped: ran no build/tests (design-only; `src/ssa/provenance.cpp` does not exist). Risk if shipped as-is: the M1 negative verifies the buggy byte-scaled offset, and an empty struct can divide by zero in layout.
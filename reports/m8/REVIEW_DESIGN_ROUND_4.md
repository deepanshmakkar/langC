I'll start by reading the design document and prior reviews.```text
MILESTONE: M8 (design revision 3, round 4)
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 5
FINDINGS: F1 (MAJOR); F2–F6 (MINOR)
EVIDENCE: reports/m8/BLOCKER_DESIGN.md rev3; src/ssa/typed.cpp:541,557,604-637,1194-1202,1345-1348,1418-1436,1467-1541,1542-1621,1608-1780; include/langc/ssa/typed_ir.h:19-45,253-276; tests/unit/ssa_ir_test.cpp:477-595; 03_IR_AND_OPTIMIZATION_SPEC.md:62,65,68,106,110,112,114,116,120,131,134,207,211,215; SCOPE.md:511-524; TRACEABILITY.md:19-30. Read-only; nothing modified.
```

## F1 — MAJOR — N-1 is only partly closed: the memcpy kill rule is stated two ways and one §7 probe is unsatisfiable

`reports/m8/BLOCKER_DESIGN.md:162-164` says "For `memcpy` the write range is **only used to reject non-overlap** … so the dynamic-count kill is unreachable there", but `reports/m8/BLOCKER_DESIGN.md:358-359` still lists "insertvalue/aggregate.make/fatref.store/**dynamic-count memcpy killing an enum key**", next to `:370-371` "a dynamic-count `memcpy` rejected by the non-overlap check, not by a payload diagnostic".

- A dynamic count makes the range `known=false` (`:165-166`) ⇒ may alias (`:119-120`) ⇒ `:310-313` rejects the `memcpy` before any kill is observed. The `:358-359` fixture can therefore only assert the `memcpy` diagnostic — exactly the `:370-371` probe. Two entries, one fixture, contradictory expectations; round-3 N-1 correction (ii) was "delete or restate §7:358".
- The first clause of `:162-164` is independently false: §5.2 step 2 must kill overlapping enum keys on a **constant-count** `memcpy` (SCOPE.md:524 "aliasing … mutations invalidate"). Counterexample: `enum.make(e,v0)`; `memcpy(e2, src, 16)` with `e2` aliasing `e` and constant 16 (disjoint src ⇒ accepted by `:310-313`); tag guard on `e`; `enum.payload(e,v0)` → §5.2 must set the key `Unknown` (reject). An implementation that reads `:162-164` literally never kills by `memcpy` and **accepts a stale `v0` after the bytes were overwritten**. No §7 entry pins the constant-count kill (only the dynamic one at `:358`).

Correction: (i) `:162-164` → "a dynamic-count `memcpy` is rejected by §6, so its kill range is unreachable; a constant count produces a normal write range and kills aliasing keys"; (ii) delete "dynamic-count memcpy killing an enum key" from `:358`; (iii) add a constant-count `memcpy`-over-key probe.
Acceptance: no §7 entry expects a dynamic-count `memcpy` to kill; constant-count `memcpy` over an enum key rejects the later payload; `memmove(p,p,8)` accepted; `memcpy(dst,src,0)` accepted; dynamic-count `memcpy` rejected with the non-overlap diagnostic.

## F2 — MINOR — zero-size ranges: §3 "size 0 ⇒ may alias" vs §4 "count 0 writes nothing"

`reports/m8/BLOCKER_DESIGN.md:153-154` gives `memcpy/memmove/memset` a range of `count` bytes, `:161-162` says "A count of 0 writes nothing", but §3 `:119-120` says size 0 ⇒ may alias. A literal §5.2 step 2 over an `AccessRange{size=0}` kills every key of the root for `memmove(p,q,0)`/`memset(p,0,0)`, contradicting §7:367-368 ("`mem*` count 0 writes nothing"). Also asymmetric: a zero-size `aggregate.copy` is rejected (size 0 is never disjoint; §7 "overlapping ZST") while count-0 `memcpy` is accepted (`:310-312`).
Correction: "access ranges with size 0 are dropped before the kill/guard scan"; either accept zero-size `aggregate.copy` or cite `01_LANGUAGE_SPEC.md:455,459`/03:71 (zero-sized aggregates are address-only, no data moves) for the reject.
Acceptance: `memmove(p,q,0)`/`memset(p,0,0)` leave a `Definite` cell intact and the following payload still verifies; the ZST-copy and count-0 probes agree with the stated rule.

## F3 — MINOR — wrong normative citations (repeat of S-1/M8D-9, which §8 claims closed)

`reports/m8/BLOCKER_DESIGN.md:13,164,303,312` cite `03:68` for "memcpy non-overlap / memmove overlap"; 03:68 is the SSA-merge (`phi`) row — the rule is **03:65** (Memory row) and 03:134. `:14` cites `03:114` for "extractvalue pointer to an aggregate subobject"; 03:114 is `enum.make` — the rule is **03:112**.
Correction: replace all five occurrences; use 03:65 as the N-1 anchor. Acceptance: every `03:NNN` in §1–§8 resolves to the quoted rule (the design's own M8D-9 acceptance).

## F4 — MINOR — §8's conservative-limit ledger is incomplete

`reports/m8/BLOCKER_DESIGN.md:380-385` omits three false-reject classes the new rules create: (a) any `aggregate.copy/move` or `memcpy` with a symbolic operand (parameter, load/phi/select/call, `int.to.ptr.unsafe`, `enum.payload`) is rejected because disjointness is unprovable (03:211/215; §7:365-366 pins only the param/param case); (b) `extractvalue` on an `is_enum` base is rejected (`:30-33`) — a new reject class absent from §8; (c) zero-size `aggregate.copy` (F2).
Correction/acceptance: add each class with its anchor; confirm no §7 positive contradicts.

## F5 — MINOR — half the unverifiable producer invariants are recorded: `global.addr` symbol identity

`reports/m8/BLOCKER_DESIGN.md:28-29` makes the `global.addr` operand token the symbol identity, but `:41-46`, `:387-389` and `TRACEABILITY.md:26-30` record only the `stack.addr` allocation contract. Two `global.addr` of one symbol with different tokens become different `(Global,id)` roots ⇒ §3:112-116 declares them disjoint ⇒ `aggregate.copy(g1,g2)` accepted with full overlap, and a write via one token does not kill the other's enum key. The verifier cannot check tokens (nothing binds the operand to a symbol).
Correction: state equal-token ⇔ one symbol, different tokens ⇒ distinct symbols; add it beside the `stack.addr` invariant in TRACEABILITY (same class as M8D-6, no owner decision). Acceptance: traceability entry present; no §7 test relies on two tokens for one symbol.

## F6 — MINOR — document hygiene that affects traceability

(a) `reports/m8/BLOCKER_DESIGN.md:1` still says "revision 2" and `:390` "revision-2 review findings" while this is the revision-3 gate. (b) §5.4 `:243` uses `B` for the *guard* block and `:256` for the *payload* block ("B is included because `read_block` dominates B"), colliding with §5.3's `IN[B]`. (c) §5.4 `:243-244`'s `bool.eq` branch is dead: `enum.tag` is u32 and pass 1 requires `bool.eq` operands to be `bool` (`src/ssa/typed.cpp:1194-1202`); only `icmp eq` (u32) is possible.
Correction: bump the header/version, rename the guard block `G`, drop `bool.eq` or state "`icmp eq` only". Acceptance: header matches the ledger round; no shadowed block symbol; no dead rule.

## Answers to the specific hunts

- **M8D-12 — CLOSED, no model change.** §3:102-109 makes `extractvalue` a value with a fresh wild symbolic root in both bullets (consistent; no clause still grants field provenance), §1.3:30-33 rejects an `is_enum` base, §8:383-385 records the limit, §7:347-348 replaces the positive with the Holder negative. The round-3 Holder shape now fails: the make's range is `(Symbolic(q),0,16)`, the key is `(Symbolic(P),0,16)`, different symbolic roots may alias (§3:114-116) ⇒ §5.2 step 2 sets `Unknown`; the make is after the tag read ⇒ §5.4 scan dirty ⇒ no refine ⇒ `enum.payload` rejects. The §1.3 reject is a restriction, not a typing/model change.
- **N-1 — residual F1.** §4:159-166, §6:310-313, §7:369-371, §8:381-384 are mutually consistent (dynamic-count `memcpy` rejected, `memmove`/`memset` accepted and kill, count 0 accepted without a proof — sound because 03:65 requires non-overlap, vacuously true for 0 bytes). The stale `:162-164` clause and `:358-359` probe remain.
- **N-2 — CLOSED.** Base-pointee wording at §1.3:30-34, enum ops §1.4:35-37, `field.addr` base "non-enum struct" §3:93-97, tag pointee §5.4:247-248; copy/move keys use both operands (§5.1:183-184, fixing round-3's "operands[0] only"). `field.addr(s,0)` with `s: *mut S`, `S{e:E}` accepted; `field.addr(p,0)` with `p: *mut E` rejected; pinned at §7:328-329,371-372. Non-blocking: `element.addr`/`slice.element.addr` are not gated on `is_enum`; they require a bounds proof (`src/ssa/typed.cpp:919-933`), so I found no proof bypass, but "enums use enum.*" would be tighter if they were gated or explicitly exempted.
- **N-3 — CLOSED; no stale-definite false accept.** §5.4:262-266 runs the scan unconditionally with no fast path. Because `read` dominates B, every `W` with `dominates(read,W) ∧ canReach(W,B)` lies on a read→B path, and any aliasing write there maps the cell to `Unknown`, or `Definite{w}` for an `enum.make(w)`; `w≠v` rejects and `w==v` is re-established by that write, so the retained state is never stale. The read-block index exception is sound (a back edge re-executes the read).
- **N-4 — CLOSED and writable.** §7:333-334 (unit payload, unit-only enum), :334 (`*const E`), :371-372 (`is_enum`-op rejects), :335-337 (loop-back positive with "fails if the read-block index exception is removed"), :372-373 (N-3 pin). Against the current verifier: unit payload is `inst.results.empty()` at `src/ssa/typed.cpp:1775`; `enum.tag`/`enum.payload` never check the qualifier (1600-1621) so `*const E` works; unit-only enum layout is pinned by §2:64; `enum.tag` on a `*mut unit`-like non-aggregate is rejected by the existing `Aggregate` require.

## Round-2 closure / integration

No regression of the round-2 claims (spot-checked against rev 3): C2-1 lattice/join `:186-195`; C2-2 replay `:214-216`; C2-3 external-enum refine `:250-259`; C2-4 type in the cell `:225-228,267-269`; C2-5 propagation collected before step 2 `:207-212`; C2-6/§5.5 deletion `:280-289`; C2-7 provenance-key tag match `:271-272`; C2-8 unreachable `IN=Unknown` `:191-193`; M1-1 symbolic wild roots `:111-123`; M1-2 no size in provenance `:79`; M1-3 element scaling via §1.5 (03:131); M1-4 reinterpret `known=false` `:86-89`; M1-5 full §4 opcode coverage `:145-157`; M1-6 field offsets/padding/`__int128` `:56-69`; M1-7 no fixed point `:130-133`.

Integration is implementable and source-semantics-neutral: `CMakeLists.txt:136-138` is exactly the `langc_ssa` list (design citation correct); `fromSsa` (`src/ssa/typed.cpp:2318-2331,2378-2395`) emits scalar-only types and no `stack.addr`/enum/`mem*` op, so the new requires cannot alter the driver projection; the only existing `stack.addr`/enum/`mem*` fixtures are the negative catalogue `tests/unit/ssa_ir_test.cpp:477-595` (`assert(threw)` at `:590`), so both the new requires and the deleted heuristics cause no regression; pass 2 can reuse the local `cfg` (`:557`) and `dominates` (`:604-637`). No `spec/` or `SCOPE.md` edit, no genuine owner decision — F1–F6 are restrictions/text fixes.

Skipped: builds and probe execution (paper review; no implementation exists). Risk: F1's stale §4 sentence plus the §7 duplicate is exactly the kind of text an implementer follows literally, which would leave a constant-count `memcpy` clobber unkilled.
I'll start by reading the review artifacts and code in parallel.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 4
FINDINGS: R5-1..R5-5
EVIDENCE: `reports/m8/BLOCKER_DESIGN.md`; `reports/m8/REVIEW_DESIGN_ROUND_4.md:14-17`; `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:62,65,106,112,131,207,211,214,215`; `src/ssa/typed.cpp:232-234,541-637,1194-1209,1345-1391,1453-1621,1628-1781`; `tests/unit/ssa_ir_test.cpp:477-595`

**R5-1 — MAJOR (round-4 F1 residual; N-1 still open)** — `reports/m8/BLOCKER_DESIGN.md:382` vs `:263-268`; anchor 03:62, SCOPE.md:524; shape at `reports/m8/REVIEW_DESIGN_ROUND_4.md:14`.
Evidence: constant-count `memcpy(e2,src,16)` before the tag read kills the key to `Unknown` in §5.2, but §5.4's scan starts at the later tag read, sees no write between read and edge, and sets `Definite{v0,E}` "regardless of the incoming state". The round-4 counterexample shape (`enum.make(e,v0); memcpy; tag guard; enum.payload(e,v0)`) is therefore **accepted**, not rejected. No stale `Definite` survives the dataflow — the kill works — but §7:382's "memcpy over an enum key rejecting the later payload" is false in the shape that motivated F1. Only a memcpy between the tag read and `cond_br` (or after it in `G`) dirties the scan and rejects.
Correction: pin the F1 probe to `tag read → memcpy → cond_br`; add the pre-read shape as an accepted M8D-4/03:62 fixture; state that the kill is observable only when no fresh tag guard follows.
Acceptance: (i) make→memcpy→guard→payload accepted via the fresh guard and documented; (ii) make→tag-read→memcpy→cond_br→payload rejected; (iii) make→memcpy→payload without a guard rejected; §7 carries no unqualified "rejects" claim.

**R5-2 — MINOR** — `reports/m8/BLOCKER_DESIGN.md:404-406` vs `:124-127`, `:371`, `:324-326`; anchors 03:214 (not 03:211/215).
Evidence: §8(a) says "any `aggregate.copy/move` or `memcpy` with a symbolic operand … is rejected", contradicting the §7 M1 positive `field.addr(param,f0)` vs `field.addr(param,f1)` accepted for `aggregate.copy` (same symbolic root, known disjoint offsets, §3:126), and the §6 count-0 memcpy accepted "without a disjointness proof". For a parameter/load/phi operand the governing rule is 03:214 ("unknown pointers may alias every distinct object"); 03:211 is distinct *stack* objects and 03:215 is unsafe-derived.
Correction: narrow (a) to unknown-range operands (load/phi/select/call/`int.to.ptr.unsafe`/`enum.payload`, reinterpret- or dynamic-offset-derived) and different symbolic roots; keep same-root known-offset copies and count-0 memcpy accepted; cite 03:214, 03:215 only for unsafe-derived.
Acceptance: §8(a) no longer contradicts §3/§7; the M1 positive and count-0 memcpy probe remain accepted.

**R5-3 — MINOR** — `reports/m8/BLOCKER_DESIGN.md:42-44`; anchor 03:131; `src/ssa/typed.cpp:232-234`.
Evidence: `sameType(*inst.type,*operand_type(0))` on pointers compares `mutable_qualifier`, so `*mut u64` base → `*const u64` result is rejected, while 03:131 says "same-pointee raw pointer". This restriction is not in §8's false-reject list.
Correction: compare pointees only, or add the qualifier restriction to §8 as an accepted false reject.
Acceptance: `p:*mut u64; q=ptr.offset.unsafe(p,2):*const u64` either verifies or is explicitly documented as rejected.

**R5-4 — MINOR** — `reports/m8/BLOCKER_DESIGN.md:95-99` vs `:282-283`; anchors 03:106, M1-4.
Evidence: the constant-delta branch of `ptr.offset.unsafe` never states whether a base with `known=false` stays false. If an implementer resets `known=true` because the delta is constant, `reinterpret`+offset regains a key and can refine/prove a tag: `r=ptr.reinterpret.unsafe(e); q=ptr.offset.unsafe(r,0):*mut E; enum.tag(q); guard; enum.payload(q,E,v)` — contradicting §5.4's "reinterpret-derived tag read … cannot refine or prove".
Correction: state that `known=false` is sticky (a known=false base stays known=false; only the offset may change).
Acceptance: the reinterpret+offset tag-read fixture cannot refine/prove; §5.4's limit holds for every offset path.

**R5-5 — MINOR** — `reports/m8/BLOCKER_DESIGN.md:227-228`; no spec anchor.
Evidence: "Edge state is `OUT` plus the guard refinement in section 6" — the refinement is §5.4 (`:255-285`), while §6 (`:312-316`) is the pass-2 overlap/dataflow ordering. Only this cross-ref is wrong; `:170` and `:213` cite §6 correctly.
Correction: "section 5.4".
Acceptance: the cross-ref resolves; §5.2 does not point at §6 for the refinement.

Closed on independent check: M8D-12 (§3 fresh wild symbolic root, §1.3 reject, Holder shape fails because the make key and q key are different symbolic roots and the make is after the read); N-2 (base non-enum struct; copy/move keys use both operands; element.addr/slice.element.addr bound by proofs, no bypass); N-3 (unconditional scan, read dominates B, no stale state); N-4 (unit/unit-only, `*const E`, is_enum-op rejects, loop-back positive); round-4 F2 (size-0 dropped before Apply/kill/scan; ZST copy rejected, count-0 memcpy accepted — coherent, probes satisfiable), F3 (all citations now 03:65/112/131/62; no 03:68/114), F5 (§1.2/§1.6/§8 + `TRACEABILITY.md:24-27` equal-token⇔one-symbol), F6 (header rev4, guard block G, bool.eq only as an impossible-case note); F4 classes present but (a) misstated per R5-2. Pass-2 reordering preserves C1/C2: overlap rejection is a must-not-write rule independent of dataflow; §5.3 replays all in-block writes via `Apply [0,i)`, and §5.4's scan covers cross-block writes. Plan remains source/spec-neutral (§8; `typed.cpp:2318-2331,2378-2395` emits no enums/aggregates/mem*).

Skipped: executing the proposed probes or fuzzing the existing verifier. Risk: an implementer may encode the round-4 F1 shape as a test and "fix" the failure by suppressing the fresh-guard refinement, which would silently break M8D-4/C2-3.
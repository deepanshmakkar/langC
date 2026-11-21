I'll read the design doc, prior reviews, spec anchors, and cited code.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 3
FINDINGS: N4B-1, R52-1, R53-1
EVIDENCE: `reports/m8/BLOCKER_DESIGN.md`, `reports/m8/REVIEW_DESIGN_ROUND_5.md`, `reports/m8/REVIEW_DESIGN_ROUND_3.md`, `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md`, `src/ssa/typed.cpp`, `tests/unit/ssa_ir_test.cpp`

- **MINOR — N4B-1: N-4b loop-back test contradicts §5.4 scan.**
  `reports/m8/BLOCKER_DESIGN.md:267-278` scans every `W` with `dominates(read_block,W) && canReach(W,G)`. In the N-4b fixture (`:356-358`), `R` is the loop header, `H` is the latch with `store(e,v1)`, and `H→R`; `R` dominates `H`, and `H` can reach `G` via `H→R→G`. Therefore `H` **is scanned**, the store aliases `key(e,E)`, the edge to `G` is not refined, and `IN[G]` is `Unknown`; the payload rejects. §7 says this fixture is accepted. Also, `R` has no pre-read write, so the claim “fails if the read-block index exception is removed” is not exercised.
  Spec anchor: 03:62; 03:134.
  Correction: define the scan over forward paths from `read_block` to `G` that do **not** re-enter `read_block` (e.g. `canReachAvoiding(W,G,read_block)`, or cut back-edges into `read_block`), and add an aliasing write before the tag read in `R` to test the index exception.
  Acceptance: N-4b accepts; adding `H` to the scan or scanning `R`’s pre-read write rejects; C2-3/C2-6 still accept.

- **MINOR — R52-1: §8(a) still omits mixed symbolic/non-symbolic roots.**
  `reports/m8/BLOCKER_DESIGN.md:413-418` lists unknown-range operands and “different symbolic values.” A copy such as `memcpy(dst = stack.addr S, src = param p, count = 8)` has two known ranges but roots `Allocation(S)` and `Symbolic(p)`; §3 (`:120-132`) says symbolic vs non-symbolic may alias, and §6 (`:308-339`) rejects it. §8 says all retained false rejects are documented, but this class is not. No direct §3/§7 contradiction; §6’s rejection is consistent with §3, and §7’s same-root known-disjoint/count-0 positives remain accepted.
  Spec anchor: 03:214 (unknown pointers may alias); 03:211; 03:215 only for unsafe-derived.
  Correction: add “or one symbolic and one non-symbolic root” to §8(a), or state the general rule: accepted only for distinct non-symbolic roots or same-root known-disjoint ranges.
  Acceptance: the mixed-root probe is documented and rejected; `field.addr(param,f0)` vs `field.addr(param,f1)` and count-0 memcpy still accept.

- **MINOR — R53-1: sameType comparison is correct, but the design dereferences possibly-null pointees.**
  `reports/m8/BLOCKER_DESIGN.md:42-46` compares `*inst.type->pointee` with `*operand_type(0).pointee`. `sameType` at `src/ssa/typed.cpp:232-234` correctly compares pointer qualifiers and pointees, so comparing pointees allows `*mut u64→*const u64` per 03:131. However, `PtrOffsetUnsafe` at `src/ssa/typed.cpp:1386-1391` only checks `kind == Pointer`; it does not require non-null pointees, unlike `FieldAddr`/`ElementAddr`/`Load`. `Type::pointer()` at `src/ssa/typed.cpp:196-202` does not validate the pointee, so malformed typed IR can reach `sameType(*nullptr, ...)` and crash instead of producing the existing diagnostic.
  Spec anchor: 03:131; 03:106.
  Correction: require `inst.type->pointee && operand_type(0).pointee` before dereferencing/comparing.
  Acceptance: a malformed null-pointee `PtrOffsetUnsafe` fixture throws `std::runtime_error` with no crash; the `*mut u64→*const u64` positive verifies.

Independent checks: R5-1 is fixed for the specified fixtures — `make→constant memcpy→fresh tag→guard→payload` is accepted (pre-read memcpy is outside the scan; the fresh read overwrites the kill), `tag→memcpy→cond_br` is rejected (post-read aliasing write), and `make→memcpy→payload` without a guard is rejected (`Unknown`). The “observable only without a fresh tag guard” statement is sound for a kill before the read; the broader “kill after the read is stale” wording needs the N4B-1 path caveat. R5-2 is narrowed correctly, with the residual documentation gap above. R5-3’s sameType behavior is correct; only the null-pointee robustness remains. R5-4 is closed: the sticky rule at `:100-101` is global, `field.addr` states it explicitly, and `element.addr`’s unknown-base rule plus stickiness prevents reinterpret+offset from regaining a key. R5-5 is fixed (`§5.2` now cross-references `§5.4`).

Closure: M8D-12; N-1, N-2, N-3; N-4a/c/d; F1, F2, F3, F5, F6 are closed. N-4b remains open as N4B-1. F4’s round-4 classes are closed, with the §8(a) residual tracked as R52-1. The plan remains source/semantic/spec-neutral: no source, sema, MIR, or spec change; only the typed model, provenance helper, CMake wiring, and verifier checks.

No repository files were modified.
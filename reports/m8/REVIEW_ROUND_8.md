I'll start by reading the governing documents and verifying artifact identity.MILESTONE: M8
VERDICT: **NEEDS_CHANGES**
CRITICAL: 2  MAJOR: 7  MINOR: 1
FINDINGS: R8-01 … R8-09

## Prior-finding verification

| Finding | Result |
|---|---|
| R7-01 descriptor fixed point | **Fixed.** A1 (higher-id path missing store) rejected; A2 (both paths store) accepted. `src/ssa/typed.cpp:971-1001`. |
| R7-02 slot+carrier / layout / memcpy | **Partial → R8-01.** A3 (wrong carrier) rejected, but A4 (`*i32` slot), A5 (memcpy over live descriptor), and A6 (stale carrier after same-slot overwrite) all accepted. |
| R7-03 signed `DivisionOverflow` | **Fixed.** B1 signed overflow accepted, B2 signed divide-by-zero accepted, B4 `fromSsa` MIN/-1 emits `DivisionOverflow` and verifies, G8 unsigned `DivisionOverflow` rejected. |
| R7-04 aggregate/enum shape/proof | **Partial → R8-02/R8-03.** Proof dominance still missing; aggregate operand model contradicts the spec. |
| R7-05 unreachable dominance | **Partial → R8-04/R8-05.** The bypass probe is rejected, but valid unreachable cycles are false-rejected; descriptor joins also count unreachable predecessors. |
| R7-06 guarded unreachable use | **Fixed.** G9 rejected. `src/ssa/typed.cpp:822-875`. |
| R7-07 construct/rename | **Not fixed → R8-06.** Admitted in `FIXES_ROUND_7.md:10`. |
| R7-08 sret/env | **Partial → R8-07.** E1 accepted sret of an unrelated aggregate plus `i32` environment. |
| R7-09 tests | **Not fixed → R8-08.** No positive coverage for the required families. |
| R7-10 `EnumPayload` effect | **Not a defect.** Spec 03:207 says `enum.payload` is pure and computes an address without loading a non-unit payload; `Effect::None` is correct. `FIXES_ROUND_7.md:11` claiming `ReadMemory` is false. |
| R7-11 duplicate check | **Fixed.** |
| R7-12 docs | **Partial → R8-09.** |

## Findings

### R8-01 — CRITICAL: descriptor state is unsound; layout, overwrite, memcpy, and call invalidation are not modeled
- `src/ssa/typed.cpp:1356-1368`: `memcpy`/`memmove`/`memset` validate only arity and pointer/usize types.
- `src/ssa/typed.cpp:1012-1023`: descriptor analysis does nothing for those intrinsics or calls.
- `src/ssa/typed.cpp:1429-1448`: load/store only test the `(slot, carrier)` initialized set; the slot pointee is only checked to be a pointer, not a 16-byte descriptor. `FatrefStore` inserts and never erases or overwrites a slot state.
- `include/langc/ssa/typed_ir.h:270`: `copy_transfer` is never read anywhere in `src/ssa/typed.cpp`.
- Spec 03:128 requires every addressable slot to have one descriptor state, invalidated by any write that does not preserve metadata, and explicitly rejects generic byte-copy of a live descriptor. Spec 03:233 lists this exact verifier error. Spec 03:33 requires explicit 16-byte descriptor storage.
- Evidence: A4 `*i32` descriptor slot accepted; A5 `fatref.store` → `memcpy(desc, desc, bytes)` → `fatref.load` accepted; A6 store carrier 0, store carrier 1 to the same slot, then load carrier 0 accepted. Unknown calls with `WriteMemory` are likewise not tracked.
- Correction: model one per-slot state (carrier, reference kind, pointee, mutability, region/loan set, initialized), enforce exact descriptor layout/alignment and pointee type, invalidate on overwrite/memcpy/memmove/memset/raw may-write/unknown calls, and implement copy/move mode.
- Acceptance: A4/A5/A6 rejected; valid store/load and compatible join accepted; a memcpy preserving metadata accepted only with proof.

### R8-02 — CRITICAL: `enum.payload` proof is not required to dominate the use
- `src/ssa/typed.cpp:1403-1412` validates only that the proof is canonical, in range, and has `base_token == operands[0]`; there is no dominance check.
- Proof dominance is enforced only for `element.addr`/`slice.element.addr` at `src/ssa/typed.cpp:890-906`.
- Spec 03:62, 03:116, 03:167, and 03:229 require a dominating matching-variant proof and reject uses at joins or on the false edge.
- Evidence: H1 payload inside the proof block accepted; H2 payload in a non-dominating trap block accepted.
- Correction: require `dominates(proof.block, payload.block)` using the same rule as element addresses; reject payloads outside the proof-success path.
- Acceptance: H1 accepted, H2 rejected.

### R8-03 — MAJOR: aggregate/enum operand model contradicts the address-only contract
- `src/ssa/typed.cpp:1383-1412`:
  - `AggregateMake`, `AggregateCopy`, `AggregateMove`, `EnumMake`, `InsertValue` only require `results.empty()`; no destination, source, field count, aggregate type, variant, or layout checks.
  - `ExtractValue`, `EnumTag`, `EnumPayload` require `operand_type(0).kind == Aggregate`, so spec-form aggregate **pointers** are rejected.
  - Extra operands and unit enum payload results are accepted; no tag/variant agreement is checked.
- Spec 03:29 says aggregates are address-only and are represented by typed pointers, never SSA values; 03:41 and 03:109-112 specify pointer-based aggregate operations; 03:207 says a unit enum payload produces no value/address.
- Evidence: G1 `AggregateMake` with no destination/fields accepted; G2 spec-form `ExtractValue` on `*Pair` rejected; G3 bare aggregate accepted; G4 `EnumTag` with extra operand accepted; G6 unit payload result accepted; G7 spec-form enum pointer payload rejected; H3 enum pointer tag rejected; H4/H5/H6 writers with no operands accepted; H7 extra operand accepted.
- Correction: represent aggregate operands as typed pointers, add explicit aggregate type/variant metadata, enforce operand counts/layout/unit-payload rules, and require tag/variant agreement.
- Acceptance: spec-form pointer fixtures accepted; G1/G4/H4/H5/H6/H7 rejected; unit payload produces no result.

### R8-04 — MAJOR: descriptor join counts unreachable predecessors and false-rejects valid code
- `src/ssa/typed.cpp:971-1001` intersects `descriptor_out` over **all** `cfg.predecessors`, without filtering `cfg.reachable`.
- Spec 03:189 assigns unreachable components a synthetic root, separate from reachable dominance; spec 03:128 joins should not admit an uninitialized state from an edge that cannot execute.
- Evidence: valid function where entry stores the descriptor and branches to block 1, while unreachable block 2 also branches to block 1, is rejected with `SSA fatref.load malformed or uninitialized descriptor`.
- Correction: intersect only reachable predecessors; treat an unreachable component’s incoming state separately.
- Acceptance: the probe is accepted; a genuinely reachable uninitialized predecessor is still rejected.

### R8-05 — MAJOR: unreachable cyclic dominance is a least-fixed-point approximation, false-rejecting valid dead code
- `src/ssa/typed.cpp:606-636` sets `memo[key] = false` before descending, so a cycle in an unreachable component poisons the query.
- Spec 03:32 and 03:189 require standard dominance with a synthetic root per unreachable component; definitions in the sole-entry block of a dead cycle dominate its successors.
- Evidence: D1 (`entry: ret`; block 1 defines `v`, branches to 2; block 2 uses `v`, branches to 3; block 3 branches to 2) is rejected with `SSA value used outside its dominator`, although block 1 is the only entry into the dead component.
- Correction: compute dominators/dominance with a synthetic root and SCC-safe iteration, or use the same reachability-aware tree construction as reachable blocks.
- Acceptance: D1 accepted; a definition in one disconnected dead component still does not dominate another component.

### R8-06 — MAJOR: `constructSsa`/`renameValues` remain non-normative
- `src/ssa/typed.cpp:1495-1497`: block definition is the **last instruction’s** first result, so a trailing non-producing instruction loses the variable definition.
- `src/ssa/typed.cpp:1558-1571`: all uses in dominated blocks are rewritten to one phi value, ignoring which definition reaches which edge.
- `src/ssa/typed.cpp:1808`: `renameValues` returns a `(block, name)` pair with `value = definitions.size()` and never mutates `function.values`; it is metadata-only.
- M8 gate, spec 08:66, requires SSA construction/destruction; spec 03:188-189 requires edge-correct phi inputs and dominance.
- Correction: track the actual defining instruction per block/edge, insert edge-specific phi incoming values, and make renaming rewrite the function’s value definitions.
- Acceptance: multi-instruction blocks, multiple reaching definitions, and loop/critical-edge fixtures produce edge-correct phis; rename results are observable in `function.values`.

### R8-07 — MAJOR: `sret`/environment validation remains incomplete
- `src/ssa/typed.cpp:1708-1718` only checks that `sret` is a pointer to some aggregate and that `environment` is in range.
- Spec 03:137 requires aggregate and fat-reference results through hidden `sret`; 03:180 requires an exact monomorphic signature, `sret_dest`, and environment pointer; 03:231/233 require invalid sret/environment and call/return region mapping to be verifier errors.
- Evidence: E1, callee returning `i32`, with `sret` pointing to an unrelated `Other` aggregate and `environment` set to an `i32` value, is accepted.
- Correction: match `sret` pointee exactly to the declared aggregate result, reject `sret` for scalar results, require `sret` for aggregate/fat-reference results, and validate environment type/closure capability and calling convention.
- Acceptance: E1 rejected; valid aggregate-return and closure-environment calls accepted.

### R8-08 — MAJOR: tests do not evidence the M8 gate
- `tests/unit/ssa_ir_test.cpp:145-162` covers only `DivisionByZero`; there is no `DivisionOverflow`, `constructSsa`, `renameValues`, descriptor join/cross-slot/memcpy/overwrite, unreachable-guard, sret/environment, or positive aggregate/enum test.
- `tests/unit/ssa_ir_test.cpp:477-596` ends with `assert(threw)`; it also marks unsafe pointer opcodes `MayTrap` although `expectedEffects` says `None`, so the asserted throw is an effect mismatch, not proof that the remaining families are verified.
- Spec 03:347 and the M8 gate (spec 08:66) require type/operand/effect tests for every instruction family, fat-reference construction/load/store/merge, bounds dominance, loops/critical/irreducible CFGs, and injected invalid states.
- Correction: add positive fixtures for each family and negative fixtures that fail specifically on the defects above; ensure the test fails when each fix is reverted.
- Acceptance: reversion testing demonstrates coverage; 19/19 passing alone is insufficient.

### R8-09 — MINOR: reports still contain false or stale claims
- `PROJECT_LEDGER.md:92` cites `reports/m8/REVIEW_ROUND_6.md`, which does not exist.
- `reports/m8/M8_IMPLEMENTATION.md:39` says `renameValues` supplies versioned analysis definitions, contradicted by the code and by `:41-43`.
- `reports/m8/FIXES_ROUND_7.md:6` says `AggregateMake` checks field count/types; the code does not.
- `reports/m8/FIXES_ROUND_7.md:11` says `EnumPayload` effect is `ReadMemory`; the code uses `Effect::None`, which is spec-correct (03:207).
- Correction: correct the claims and cite the existing round-7 review; record the remaining limitations accurately.
- Acceptance: reports match code and existing artifacts.

## Evidence

- Identity: `HEAD 36e4df34f662f26f693886523479bdc1a871476c`; 106 staged files; no unstaged/untracked files. Recomputed `git diff --cached --binary 36e4df34f662 -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/diff.sha256'` = `bd569cd8168c57a7f83bcb61072f16a6d9ed55af6326aec70737c5ecd7542d12`, matching `reports/m8/M8.diff` and `reports/m8/diff.sha256`.
- Reports: `reports/m8/checks.tsv` = 78/78 PASS; `reports/m8/test_counts.tsv` = 9 configurations × 19/19; `reports/m8/run_checks.out` = `M8 checks: 0 failure(s)`.
- Independent rebuild: clean tree copy, CMake/Ninja Debug, `ctest` = 19/19 passed. The in-repo out-of-tree build passed 16/19; the three failures (`langc_m4_e2e`, `langc_m4_differential`, `langc_version_contract`) are solely the read-only repo `.tmp` path, not code failures.
- Probes: `/home/debianuser/m8review8/probe*.cpp`; A1/A2 descriptor join, A3 carrier identity, A4 slot type, A5 memcpy, A6 overwrite, B1/B2/B4/G8 division, G1–G7/H1–H7 aggregate/enum, D1 unreachable cycle, E1 sret/env, and the descriptor-unreachable-predecessor probe.
- Driver wiring confirmed at `src/driver/main.cpp:204-207`: `langc::ssa::verify`, `typed_ssa::fromSsa`, `typed_ssa::verify`.
- No repository files were modified.

No owner-only decision or spec conflict was found; this is an ordinary `NEEDS_CHANGES`.
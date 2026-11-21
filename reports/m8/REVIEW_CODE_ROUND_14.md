**MILESTONE: M8**
**VERDICT: NEEDS_CHANGES**
**CRITICAL: 0  MAJOR: 0  MINOR: 1**
**FINDINGS: F5 (MINOR) — `tests/unit/ssa_ir_test.cpp:3094-3096`**

## Finding

### F5 (MINOR) — `element_addr_slice_operand` is not a legal slice.element.addr chain; the reported mutation result is wrong

**File:line**
- `tests/unit/ssa_ir_test.cpp:3094-3096` — fixture `element_addr_slice_operand` builds:
  ```cpp
  Instruction slice =
      instruction(Opcode::SliceElementAddr, pointer(scalar(Type::Kind::I32), false), {sliced},
                  {raw, index});
  ```
  `raw` is the **FatrefData result pointer** (`:3089-3093`), not the `FatRefValue` `fat_value` (`:3085-3088`).
- `reports/m8/FIXES_CODE_ROUND_14.md:13-16` claims removing either propagation case “makes each accept (suite red)”. That is false for the slice case.

**Spec reference**
- `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:129`: `slice.element.addr` takes `FatRefValue + exact ValueId<usize> index + matching BoundsProofId`.
- Structural check `src/ssa/typed.cpp:1453-1467` requires operand 0 to be `Type::Kind::FatRef` and `carrier_identity(inst.operands[0], inst.carrier)`; the malformed fixture would be rejected there.

**Evidence (independent ASAN+UBSAN scratch build, clang, `-DLANGC_ENABLE_ASAN=ON -DLANGC_ENABLE_UBSAN=ON`)**
- Baseline: both the committed shape (`{raw, index}`) and the spec shape (`{fat_value, index}`) throw `SSA element address length mismatch`; the suite exits 0. The committed fixture passes only because the proof-loop length mismatch fires before the structural check.
- Mutation M3 = delete `case Opcode::SliceElementAddr:` from the origin-assign group at `src/ssa/typed.cpp:964-967`, rebuild, **relink probe**:
  - committed shape → `THROW: SSA slice element address malformed`
  - spec shape → `ACCEPT (no throw)`
  - suite → rc 134: `unexpected diagnostic in element_addr_slice_operand: expected 'element address length mismatch', got 'SSA slice element address malformed'`
- Therefore the suite does redden under M3, but by an unexpected diagnostic, not by “accept”. The fixture does not exercise a valid slice origin chain, and the claim in `FIXES_CODE_ROUND_14.md:13-16` misstates the observed mutation.

**Required fix**
1. Change the operand at `tests/unit/ssa_ir_test.cpp:3096` from `raw` to `fat_value` (keep result `sliced`).
2. Update `reports/m8/FIXES_CODE_ROUND_14.md:13-16` to state that deleting the `SliceElementAddr` propagation case makes the corrected fixture **accept** (suite red with `no throw`).

**Acceptance check**
- Baseline ASAN+UBSAN suite still rejects the fixture with `SSA element address length mismatch`.
- With `case Opcode::SliceElementAddr:` at `src/ssa/typed.cpp:965` deleted, the suite fails with `no throw: element_addr_slice_operand` (fixture accepts, proving the propagation path is what rejects it), not with `SSA slice element address malformed`.
- `bash reports/m8/run_checks.sh` remains 78 PASS / 0 FAIL and 9 configurations 19/19.

## Confirmations for round-13 findings

- **F1 fixed — arity check precedes every operand read.** `src/ssa/typed.cpp:1029` `require(inst.operands.size() == 2, "SSA element address malformed");` now runs before `findProof` (`:1030`), `proof->index == inst.operands[1]` (`:1035`) and `pointer_carrier.find(inst.operands[0])` (`:1038`). Independent probes (0 and 1 operands, valid bounds proof, ElementAddr and SliceElementAddr) pass at baseline; deleting `:1029` (mutation M1) makes the suite rc 1 with `ERROR: AddressSanitizer: SEGV on unknown address 0x000000000004`, and the four probes produce SEGV 0x4 (0 operands) / `heap-buffer-overflow` (1 operand) on both opcodes. The guard is correctly placed and load-bearing.
- **F2 fixed.** `element_addr_zero_operand_proof` (`tests/unit/ssa_ir_test.cpp:2916`), `element_addr_one_operand_proof` (`:2940`) and `slice_element_addr_zero_operand_proof` (`:2964`) carry a valid proof; they stay green until M1 removes the arity require.
- **F3 partially fixed.** `element_addr_chain_operand` (`:3007`) correctly pins ElementAddr propagation: deleting `case Opcode::ElementAddr:` at `src/ssa/typed.cpp:966` gives suite rc 134 `no throw: element_addr_chain_operand`. The SliceElementAddr half is the F5 defect above.
- **F4 fixed.** `reports/m8/CODE_REVIEW_REQUEST.md:7-8` now lists rounds 1–13 with round 13 as the current source of findings; `reports/m8/FIXES_CODE_ROUND_13.md` now states the carrier-require deletion makes the fixture accept (`M6b`), not a length error.

## Evidence run

- Integrity: `sha256sum -c reports/m8/M8.diff.sha256` → `reports/m8/M8.diff: OK`; recomputed `git diff HEAD -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/M8.diff.sha256' | sha256sum` → `d71df22b03645dd1763d554c3cdd1a834b3c56e16f079ee8b2dbf4dd373aaccd`; HEAD `36e4df34f662f26f693886523479bdc1a871476c`; `git status --porcelain` staged-only, no untracked files. Re-checked unchanged at the end.
- Baseline scratch copy (tar, ASAN+UBSAN Debug): `langc_ssa_ir_tests` rc 0.
- Round-13 arity probes (ElementAddr/SliceElementAddr × 0/1 operands) under ASAN+UBSAN: all rc 0 at baseline; M1 mutation recovered SEGV/heap-buffer-overflow for all four.
- Propagation mutations: M2 (remove ElementAddr case) → rc 134 `no throw: element_addr_chain_operand`; M3 (remove SliceElementAddr case) → rc 134 with the diagnostic above; focused probe with relink: committed shape `THROW: SSA slice element address malformed`, spec shape `ACCEPT (no throw)`.
- Mutations were applied only to the disposable scratch copy; the repository was not modified.

## Owner blocker (unchanged, not waived)

`reports/m8/OWNER_BLOCKER_ROUND_7.md` remains open on slice/string source extents. This review does not waive it; M8 must not be committed until the owner decides, independent of F5.

---

Skipped: full re-audit of the 7,337-line M8 implementation (focused on the round-14 delta per request). Risk: the owner extent decision still gates M8, and F5 means the slice-origin mutation currently passes for the wrong reason.
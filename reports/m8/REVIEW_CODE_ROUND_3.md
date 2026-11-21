I'll start by verifying the diff integrity and reading the review request/prior findings.Diff hash matches (420ac8e8...). Let me read the request and prior findings.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 4  MINOR: 3
FINDINGS: R3-1 … R3-7

**Round-2 items**

- **C4 — PASS.** `src/ssa/provenance.cpp:742-746` has the required `|| key.root.kind == Root::Kind::Symbolic`. `enum_global_write` (`tests/unit/ssa_ir_test.cpp:955-1010`) rejects with `SSA enum.payload tag guard is invalidated before the payload`; reverting that term makes it accepted. Current working tree also adds the concrete-unrelated-root positive control at `:999-1031`.
- **m4 — algorithm correct, repository fixture invalid.** See R3-2.
- **m3 — insufficient.** See R3-3.

---

### R3-1 — MAJOR — review artifact is stale while the working tree changes
**File:** `reports/m8/M8.diff:1`, `reports/m8/M8.diff.sha256:1`, `src/ssa/typed.cpp:97-99`, `tests/unit/ssa_ir_test.cpp:999-1041`
**Spec:** `AGENTS.md` exact-diff review rule; `SCOPE.md:511-524`
**Evidence:** `M8.diff` hashes to `420ac8…`, matching its working `.sha256`, but it is timestamped 19:57 and excludes unstaged fixes made at 20:12. `git status` shows `AM src/ssa/typed.cpp`, `AM tests/unit/ssa_ir_test.cpp`, `AM reports/m8/M8.diff.sha256`; `git diff --stat` is 3 files, +55/−7. The staged `.sha256` is still `6a4056…`; `M8.diff` is not in the index. `checks.tsv` (19:57) and `test_counts.tsv` (19:51) predate the fixes. Current Debug suite exit 0, but the 9-config evidence does not cover the current tree.
**Correction:** freeze the writer, stage all M8 changes, regenerate `M8.diff`/`.sha256`, rerun all 9 configs, and review only that frozen hash.
**Acceptance:** `git diff HEAD` empty; `sha256sum -c` passes; `M8.diff` contains the current fixes; checks/log timestamps postdate the freeze; 9 configs × 19/19.

### R3-2 — MAJOR — `enum_i32_offset` does not pin `extendSigned`
**File:** `tests/unit/ssa_ir_test.cpp:1062,1068,1080`; `src/ssa/typed.cpp:1539-1540`. Frozen artifact also has `git show :tests/unit/ssa_ir_test.cpp:939,1022,951,1034`.
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:106` (enum.make validity), `:110`, `:232` (operand diagnostics)
**Evidence:** `signed_zero = integer_constant(..., u32(), 0)` is used as the tag for a **variant 1** make. `src/ssa/typed.cpp:1539-1540` requires `tag.immediate == inst.variant`, so the verifier throws `SSA enum.make tag/variant mismatch` before provenance. The `expectThrow` therefore passes even if I32 offsets are wrongly zero-extended. The frozen `narrow` fixture has the same defect (`narrow_zero` with variant 1); current only fixed `narrow` to `narrow_one`. Corrected scratch fixtures using tag `1` reject with `SSA enum.payload lacks a definite matching variant`; mutating I32 to zero-extend makes `enum_i32_offset` accepted, and mutating U8 to sign-extend makes `enum_u8_offset` accepted.
**Correction:** add `signed_one = integer_constant(..., u32(), 1)` and use it for the variant-1 make; keep `signed_zero` for the variant-0 make. Apply the same to frozen `narrow`; assert the rejection reason, not only that something threw.
**Acceptance:** I32-zero-extension mutation fails at `enum_i32_offset`; U8-sign-extension mutation fails at `enum_u8_offset`; fixed code passes; neither throws `tag/variant mismatch`.

### R3-3 — MAJOR — catalogue smoke test is vacuous and the design matrix is incomplete
**File:** `tests/unit/ssa_ir_test.cpp:479-600` (`:539` first invalid `StackAddr`, `:557` `ExtractValue`, `:587` smoke comment); `reports/m8/BLOCKER_DESIGN.md` §7 (≈`:351-420`)
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:207,211,214,215`; `SCOPE.md:511-524`
**Evidence:** `testRemainingOpcodeFamilies` builds ~55 instructions and then performs one `assert(threw)`. The first instructions include a `StackAddr` with no allocation, so verification throws there and every later opcode/effect contract is dead. Many later catalogue entries are themselves invalid, so the test cannot establish “shape/effect only” coverage. The separate tests omit much of the approved design matrix: loop-back accepted, sibling cycle rejected, tag through `ptr.qualify`, `enum.make` through `field.addr` of a symbolic param, guard-block write after compare, fresh tag after `aggregate.move`, unit/unit-only enum, `*const E`, P4 reversed/merge/back-edge, Holder extractvalue, and M1 pointer/phi/select/int.to.ptr cases. `moved_overlapping` has no payload and `copied` reads the tag after the copy, so copy/move transfer is untested.
**Correction:** split the catalogue into valid context + one target instruction per opcode with exact-error assertions; add the design §7 fixtures; make `copied`/`moved` read the tag on the source and consume the payload on the destination.
**Acceptance:** every catalogue instruction is reached; removing any one effect/operand check fails a test; design-matrix rows are individually represented; 19-test count grows accordingly.

### R3-4 — MAJOR — Unit `extractvalue` is a false reject
**File:** `src/ssa/typed.cpp:97-99`, `:1558-1575`; `tests/unit/ssa_ir_test.cpp:1033-1041`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:116,207`
**Evidence:** `ExtractValue` allows a Unit field with `results.empty()` (`:1558-1575`), but `expectedEffects` returns `None` only for a Pointer result and `ReadMemory` otherwise. A Unit extraction therefore requires `ReadMemory`; a spec-valid pure Unit extraction with `Effect::None` is rejected. The current `extract_pointer` test covers only a pointer field; there is no Unit case.
**Correction:** return `None` for Unit as well as pointer results; `ReadMemory` only for scalar results. Add a Unit extraction test with `Effect::None`.
**Acceptance:** Unit extract with `None` verifies; scalar extract with `None` is rejected; pointer extract with `None` verifies.

### R3-5 — MINOR — `global.addr` accepts any SSA value as a global identity
**File:** `src/ssa/typed.cpp:1354-1358`; `src/ssa/provenance.cpp:195-197`; fixture use at `tests/unit/ssa_ir_test.cpp:962`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:116,207`
**Evidence:** The only structural check is one pointer result and a nonempty operand. Provenance uses the operand’s value id as `Root{Global, id}`. The C4 fixture itself passes a pointer parameter, and two different SSA ids for one symbol are treated as disjoint.
**Correction:** introduce/require a symbol id or global table and reject pointer operands, or document this as an explicit modeling limitation.
**Acceptance:** malformed pointer-operand `global.addr` is rejected; two addresses of one symbol alias; C4 fixture adapted if needed.

### R3-6 — MINOR — `ptr.offset.unsafe` accepts non-`isize` widths and loses large 64-bit negatives
**File:** `src/ssa/typed.cpp:1392-1397`; `src/ssa/provenance.cpp:292-318`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:131`
**Evidence:** The verifier accepts any integer delta; a 64-bit immediate above `INT64_MAX` is treated as unknown, so `-1` encoded as `0xffff…` is a false reject. The U8/U32 handling is a deliberate design deviation but is not documented.
**Correction:** require `isize` (or explicitly document the narrow-integer extension) and decode the full signed 64-bit range.
**Acceptance:** out-of-spec deltas are rejected or documented; `-1` i64 works; no spurious unknown.

### R3-7 — MINOR — copy/move provenance transfer is not pinned by tests
**File:** `tests/unit/ssa_ir_test.cpp:871-894` (`copied`), `:896-915` (`moved_overlapping`)
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:112,207`; design §7
**Evidence:** `copied` performs `AggregateCopy` before the tag read at `:881`; the CondBr true-edge refinement sets the destination `Definite` regardless of the copy handler, so the test passes even if copy transfer is broken. `moved_overlapping` only checks that `Memmove(slot,slot,16)` is accepted and has no `EnumPayload`.
**Correction:** read the tag on the source, copy/move to the destination, then consume the destination payload; add an unknown-variant source negative; add a payload to the overlapping move test.
**Acceptance:** disabling the copy/move cell-transfer branch fails the new positive; overlapping move with payload behaves as specified.

---

No owner decision is required; all findings are implementer-fixable. C4 is the only round-2 critical that is fully closed. I made no repository writes; the scratch builds were under `/home/debianuser`, and the review result is ready for the implementer to save at `reports/m8/REVIEW_CODE_ROUND_3.md`.
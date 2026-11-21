MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 1  MINOR: 3

Integrity: `reports/m8/M8.diff` verifies (`sha256sum -c` → OK), and the worktree diff hash matches the recorded `1a501383928e8289952a606800cfcad5778c37ca39b2b669677ca76dbae2e0a3`. The reviewed sources are the staged set at HEAD `36e4df34f662`; no repository files were modified. Scratch builds were under `/dev/shm`.

---

### C1 — CRITICAL — unchecked SSA result value types allow a type-confused OOB store

- **File:line:** `src/ssa/typed.cpp:1382-1396` (`SliceElementAddr`), `src/ssa/typed.cpp:1372-1381` (`ElementAddr`), `src/ssa/typed.cpp:1421-1432` (`Store`); the existing check is available but unused at `src/ssa/typed.cpp:1081-1082`.
- **Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:121` (slice element address result), `:233` (verifier must reject mismatches); `reports/m8/BLOCKER_DESIGN.md:471-472` (“Only `ptr.reinterpret.unsafe` may change a pointee type”).
- **Evidence:** probe `oob_u8_u64` was **ACCEPTED**. It builds a carrier of element `u8`, data `ptr<u8>`, length `L`, bounds proof `index=0 < L`; `SliceElementAddr` has `inst.type = ptr<u8>` but its result value is declared `ptr<u64>`; a following `Store u64` uses that result. The verifier accepts the mismatch and the store, so at `index == L-1` the 8-byte store writes past a `u8` element. A second probe, `result_mismatch`, accepted `SliceElementAddr` with `inst.type = ptr<u64>` and result value `ptr<i32>`. `FatrefStore` was separately rejected by provenance, but direct `Store` is not.
- **Required fix:** enforce the declared result value type against `inst.type`. At minimum add `require_result(0, *inst.type)` to `ElementAddr`, `SliceElementAddr`, `FieldAddr`, `Load`, `FatrefMake`, `FatrefLoad`, `FatrefData`, `FatrefLength`, `SliceFromArray`, `StringLiteral`, `StackAddr`, and `GlobalAddr`; a central check for all `hasOneResult(inst)` is simplest. Add a negative fixture with the `u8`/`u64` mismatch.
- **Acceptance:** the OOB probe is rejected with `SSA result type mismatch`; removing the new require makes the suite red on the new fixture; existing tests remain green.

---

### M1 — MAJOR — R8-2 fatref-parameter carrier residual is not recorded in design §8

- **File:line:** `src/ssa/typed.cpp:1057-1065` (comment claims “design §8”); `src/ssa/typed.cpp:1696-1709` (projection); `reports/m8/BLOCKER_DESIGN.md:431-488` (no such entry); `reports/m8/FIXES_CODE_ROUND_9.md` R8-2.
- **Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:128` (call-site signature establishes the callee parameter carrier), `:233`.
- **Evidence:** corrected probe `fatref_param` was **ACCEPTED**: two valid carriers 0/1, and `FatrefData` on fatref parameter 0 with carrier 1 verifies even though carrier 1’s data/length belong to another parameter. `BLOCKER_DESIGN.md:467-472` documents slice/string extents but has no fatref-parameter carrier entry; only the lambda comment exists. This is an unmet R8-2 acceptance condition (“reject or record residual in §8/TRACEABILITY”).
- **Required fix:** either reject projections on fatref parameters (`carrier_identity` returns false for them), or add an explicit §8/TRACEABILITY entry describing the accepted residual and a fixture pinning the boundary. Do not claim §8 documents it until it does.
- **Acceptance:** §8 contains the limitation and is referenced from the code, or parameter projections are rejected; a fixture covers whichever behavior is chosen.

---

### m1 — MINOR — R8-6 `string.literal` Iconst check is not pinned; the fixture fails on GlobalAddr first

- **File:line:** `tests/unit/ssa_ir_test.cpp:2247-2265`; `src/ssa/typed.cpp:1730-1747` (GlobalAddr check at 1741, Iconst at 1742).
- **Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:130`, `:233`.
- **Evidence:** removing only `operand_made_by(1, Opcode::Iconst)` leaves the suite at rc 0; a probe with valid global data plus a parameter length was **ACCEPTED**. The fixture uses parameters for both data and length, so it fails on the earlier GlobalAddr check and never exercises the Iconst condition.
- **Required fix:** add a fixture with a valid `GlobalAddr` data operand and a non-constant length (or a non-Iconst producer), expecting `SSA string literal malformed`.
- **Acceptance:** with the Iconst require removed, that fixture makes the suite red; pristine sources reject it with the intended diagnostic.

---

### m2 — MINOR — R8-7 “defence in depth” claim is false; the operand-pointee check is unpinned

- **File:line:** `tests/unit/ssa_ir_test.cpp:2267-2273` (comment and `null_pointee_parameter`); `src/ssa/typed.cpp:1264-1269`; null-pointee values are accepted at `src/ssa/typed.cpp:1348-1351` (`StackAddr`) and `1353-1356` (`GlobalAddr`).
- **Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:106`.
- **Evidence:** probe `stack_only` was **ACCEPTED**, proving null-pointee values can be defined by `StackAddr`; with the operand-pointee clause removed, the suite stayed at rc 0 and probe `null_reinterpret` was **ACCEPTED**. The operand check is the only barrier, not defence in depth. The fixture only pins the parameter path.
- **Required fix:** correct the comment and add a fixture that builds `StackAddr ptr<none>` then `PtrReinterpretUnsafe` to `ptr<u8>`, expecting `SSA pointer reinterpret malformed`.
- **Acceptance:** removing the operand-pointee require makes the suite red on that fixture; the comment no longer claims definition-time rejection.

---

### m3 — MINOR — R8-1 fixture/report description does not match the fixture

- **File:line:** `tests/unit/ssa_ir_test.cpp:2080-2113`; `reports/m8/FIXES_CODE_ROUND_9.md` R8-1.
- **Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:121`, `:233`.
- **Evidence:** the actual fixture uses `index = Iconst(0)`, `bound = Iconst(1000)`, and carrier length `fn.parameters[2]`; the report claims carrier length 1, bound 1000, index 999. The length require is still genuinely pinned: mutation `M_proof_length` made the suite rc 134 and the targeted slice probe was accepted only under mutation.
- **Required fix:** either change the fixture to carrier length `Iconst(1)`, proof length `Iconst(1000)`, index `Iconst(999)`, or correct the report to the actual values.
- **Acceptance:** fixture and report agree; mutation of the length require still turns the suite red.

---

### Verified fixes / no-finding notes

- **R8-1:** length require exists at `src/ssa/typed.cpp:966-969`; mutation turns the suite red. Only the fixture description is wrong (m3).
- **R8-2:** produced-carrier pin works for `FatrefMake` and `SliceFromArray`; removing `carrier_identity` turns the suite red. The parameter residual remains undocumented (M1). The `FatrefLoad`/`StringLiteral` map entries have no dedicated projection fixture.
- **R8-3:** the new proof-bearing fixture at `tests/unit/ssa_ir_test.cpp:2056` pins the constness check; removing it produced `no throw: element_addr_const_to_mut`. The old duplicate at `tests/unit/ssa_ir_test.cpp:1848` remains and still fails for missing-proof, not constness; rename/remove it for clarity.
- **R8-4:** shared `FatrefData`/`FatrefLength` predicate is present at `src/ssa/typed.cpp:1696-1709`; mutation of the carrier pin turns the suite red. No length-only fixture, but the predicate is shared.
- **R8-5:** proof-carrier mismatch is pinned; mutation turns the suite red.
- **CMake `-Wno-error=array-bounds`:** no finding. It is GNU-only and test-target-only (`CMakeLists.txt:229-236`), still emits the warning, and the GCC 14.2 `-O3` report is a known `std::vector` false positive; asan/ubsan configurations still run.
- **Owner blocker:** `reports/m8/OWNER_BLOCKER_ROUND_7.md` (slice/string source extents) remains open and is not waived by this review. It is independent of C1/M1 but still blocks committing M8.

### Evidence run

- `sha256sum -c reports/m8/M8.diff.sha256` → `reports/m8/M8.diff: OK`.
- `git diff HEAD -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/M8.diff.sha256' | sha256sum` → `1a5013...e0a3`, matching the recorded hash.
- Local clang++ 19.1.7 `-std=c++20 -O1 -g -UNDEBUG -Iinclude -Wall -Wextra -Werror` build of `typed.cpp`, `provenance.cpp`, `ssa.cpp`, and `ssa_ir_test.cpp`; `./ssa_ir_tests` → rc 0.
- Mutation matrix: `M_proof_length` 134, `M_proof_carrier` 134, `M_element_mut` 134, `M_fatref_carrier` 134, `M_slice_carrier` 134, `M_string_both` 134, `M_string_global` 134; `M_string_iconst` 0, `M_reinterpret_operand` 0.
- Probes: `slice_length` rejected; `string_param` rejected; `string_global_nonconst` accepted under `M_string_iconst`; `stack_only` accepted; `null_reinterpret` accepted under `M_reinterpret_operand`; `fatref_param` accepted; `result_mismatch` accepted; `oob_u8_u64` accepted; `result_mismatch_fatrefstore` rejected by provenance.
- Stored evidence read: `checks.tsv` 78 PASS, `test_counts.tsv` 9 configurations × 19/19, `run_checks.sh`, GCC release warning log. The full 9-configuration matrix was not independently rerun; the local debug suite and targeted mutations/probes were.
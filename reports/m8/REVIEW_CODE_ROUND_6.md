I'll start by verifying the frozen diff integrity and reading the review request.Hash matches. Reading the design, previous findings, and claimed fixes.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 2  MINOR: 2

## Findings

**M8-R6-1 — CRITICAL — safe pointer conversions accept type-changing casts**
- `src/ssa/typed.cpp:1192-1197` (`RefToRaw`) and `src/ssa/typed.cpp:1198-1204` (`PtrQualify` shares the `PtrReinterpretUnsafe` case).
- Spec: `03:104-105` — `ref.to.raw` preserves `T`; `ptr.qualify` is `*mut T → *const T` with identical `T`, safe weakening only; see also `03:54`, `03:71`.
- Evidence: independent probe accepted `stack.addr *mut u64` (8-byte object) → `ptr.qualify` → `*mut {u64,u64}` → `field.addr` field 1 → `load u64`; `verify()` returned normally, i.e. an 8-byte read at offset 8 of an 8-byte object. The check only requires pointer→pointer; `RefToRaw` likewise accepts `*const T → *mut U`.
- Correction: split `PtrQualify` from `PtrReinterpretUnsafe`; require `sameType(*inst.type->pointee, *operand_type(0).pointee)` and only mut→const weakening. For `RefToRaw`, require the same pointee and forbid const→mut. Keep `ptr.reinterpret.unsafe` as the only type-changing op.
- Acceptance: `qualify_pointee_mismatch` fixture (`u64`→pair) is rejected; removing the `sameType` check turns it red; the probe above is rejected.

**M8-R6-2 — MAJOR — enum refinement launders the written enum type**
- `src/ssa/provenance.cpp:1153-1154` unconditionally writes `edge[key] = definiteCell(guard.variant, guard.enum_type, key)`; the payload checks at `:1222` and `:1229` then compare guard/payload and cell/payload, all using the guard type.
- Spec/design: `03:62`, `03:116`; design §7 C2-4/M8D-8 (`reports/m8/BLOCKER_DESIGN.md:372-380`) requires cross-type rejection at the same bytes.
- Evidence: probe accepted `E1{i32,unit}` make v0 with `i32`; `ptr.qualify` to `E2{f32,unit}`; tag/payload `E2` v0; `enum.payload` for `f32` accepted (i32 bytes read as f32). Mutation removing `!sameType(*guard.enum_type, *payload_type)` at `:1222` leaves the suite green (`tests/unit/ssa_ir_test.cpp` exit 0). `tests/unit/ssa_ir_test.cpp:1815-1842` uses `stack_pointer(choice,1)` and `stack_pointer(twin,2)`; the roots differ, so the location check at `:1220-1221` fires first and neither type check is reached.
- Correction: refine only when the incoming cell is `NotWritten`/`Unknown` or `sameType(cell.enum_type, guard.enum_type)`; otherwise leave the cell or fail. Prevent `Unknown` joins from laundering a prior different-type make (track the written enum type or include type identity in the key). Add same-key fixtures for (a) make `E1` + guard `E2` + payload `E2` and (b) make `E1` + guard `E1` + payload `E2`.
- Acceptance: both same-key fixtures are rejected with the type diagnostic; removing the refinement type guard or `:1222`/`:1229` turns at least one red; the probe above is rejected.

**M8-R6-3 — MAJOR — `slice.from.array` / `string.literal` accept undersized scalar objects**
- `tests/unit/ssa_ir_test.cpp:1672-1690`: positive fixture slices a **single i32** stack object with length 4 and verifies. `tests/unit/ssa_ir_test.cpp:1692-1710`: positive fixture builds a 5-byte string over a **single u8** stack object and verifies.
- Checks: `src/ssa/typed.cpp:1627-1641` (`SliceFromArray`) only validates pointer pointee/usize/carrier/result; `:1643-1658` (`StringLiteral`) only validates u8/immutable/ids. No compile-time `Iconst` N, allocation-extent, or `global.addr`/`.rodata` origin check.
- Spec: `03:129` requires a pointer to `[T;N]` plus compile-time `N`; `03:130` requires an immutable `.rodata` symbol; `03:141` says `global.addr` is the string-literal data source.
- Evidence: the frozen positive fixtures themselves assert that a 4-element slice over a 1-element object and a 5-byte string over a 1-byte object are valid; a later element/index access within the declared length is accepted.
- Correction: require an `Iconst` length and an allocation extent of at least `N*sizeof(T)` (track stack allocation size or add an array type); require the string data to be a `global.addr` to an immutable symbol with known size ≥ length. If the typed IR cannot express extents, record an owner-approved design/spec decision instead of accepting the undersized positives.
- Acceptance: use a real 4-element array/global string for the positive cases; a length > object extent and a stack-rooted string are rejected; removing the checks turns the fixtures red.

**M8-R6-4 — MINOR — `FatrefLoad` element/mutability check is unpinned**
- `src/ssa/typed.cpp:1592-1593`; no negative fixture. `tests/unit/ssa_ir_test.cpp:1611-1623` (`descriptor_slot_type`) only exercises `FatrefStore`.
- Spec: `03:123`, `03:128`.
- Evidence: mutation `sameType(*inst.type->pointee, *carrier->element) && inst.type->mutable_qualifier == carrier->mutable_reference` → `true` leaves the suite green. The store-side check at `src/ssa/typed.cpp:1609-1610` is pinned (mutation red).
- Correction: add `descriptor_load_slot_type` (valid store, then load with `fat_reference(u64)` or a mutability mismatch).
- Acceptance: removing the load check turns that fixture red.

**M8-R6-5 — MINOR — gate table/log provenance is not reproducible**
- `reports/m8/checks.tsv:2-3,24` uses `build-debug`, `ctest-debug`, `ssa_ir-tests`; `reports/m8/run_checks.sh:21` writes `reports/m8/logs/${name}.log`, `:80` uses `ssa-ir-tests`, `:91-93` use hyphenated names. Logs for `build-debug`, `ctest-debug`, etc. are absent from `reports/m8/logs/` and exist only under `reports/m8/logs/gate/`; stale `clang-*.log` files from 05:10 remain in `logs/gate/`.
- Evidence: all 48 rows say PASS; the underlying 7-config 19/19 logs are present, but the 48-row table cannot be reproduced verbatim from the shipped script.
- Correction: regenerate `checks.tsv` with the documented script/normalized names and log paths, or document the mapping; remove/refresh stale logs.
- Acceptance: running the gate script reproduces the 48 rows and every row’s log exists.

## Round-5 status

- **F1 resolved**: `src/ssa/provenance.cpp:958-971` requires both carriers and `destination_carrier == inst.carrier`; copy keeps the source, move erases source-carrier slots. `descriptor_copy`/`descriptor_transfer_metadata` pass; the move-erase mutation is red.
- **F2 mostly resolved**: join, carrier, fn.addr, indirect arity/argument/result, memcpy destination, slice result type, string `is_string`, char predicate, store slot type, and move erase are all mutation-red. Residual: R6-2 and R6-4.
- **F3 partially resolved**: the effect-catalogue negative now pins `"effect declaration mismatch"` at `tests/unit/ssa_ir_test.cpp:702-707`; the same-bytes cross-type rows are not genuinely covered (R6-2).
- **F4 partially resolved**: store slot type, slice result type/dispatch, and string `is_string` are pinned; the load slot-type check is unpinned; the slice/string positive fixtures are undersized (R6-3/R6-4).
- **F5 present**: conservative kills plus `insertvalue_descriptor`; not mutation-tested in this round.
- **F6 resolved**: enum layout uses `addOverflow`; the overflow guard is documented defensive because all type sizes are bounded.
- **F7 resolved**: frozen diff SHA-256 `b85d1bedb9e7f240b0f8b0f5788000c5597b0e3d8744a121a9826bd72f2cc4f0` matches; worktree source matches the frozen diff; base `36e4df34f662`.
- **F8 resolved**: the requested comments are present.

## Evidence and scope

48 PASS / 0 FAIL in `checks.tsv`; 7 configurations at 19/19 in `test_counts.tsv` and the current `logs/gate/` ctest logs. The directly executed `build/debug/langc_ssa_ir_tests` exits 0. The binary is newer than the final sources, and `M8.diff` postdates `checks.tsv`; no stale-source mismatch found. The `checks.tsv` naming/log caveat is R6-5.

Scope is clean: `git diff HEAD` contains no `spec/`, frontend, sema, HIR, parse or lex changes; only the authorized M8 typed-IR/driver/CMake/tests/reports plus the `SCOPE.md` M8 amendment and ledger. No owner-only semantic change was introduced, other than the slice/string extent gap noted above, which may require an owner-approved design decision. 14 mutation builds and 4 probes were run in scratch only; the repository was not modified.

*Not checked: F5’s provenance-kill mutation and sanitizer reruns were not independently repeated; the gate’s 7-config sanitizer logs were read, not regenerated. Risk: the slice/string extent and enum-type laundering are verifier-soundness holes reachable only through malformed typed IR; the PtrQualify hole is the most direct OOB bypass.*
**MILESTONE:** M8 (round 11)
**VERDICT:** NEEDS_CHANGES
**CRITICAL:** 0  **MAJOR:** 2  **MINOR:** 1

## Findings

### F1 — MAJOR — carrier binding is only checked for a *direct* projection base; projection chains escape
- **Where:** `src/ssa/typed.cpp:919` (`pointer_carrier`), `:923-930` (populated only for the direct results of `FatrefData`/`SliceElementAddr`), `:979-985` (lookup keyed on `inst.operands[0]` only).
- **Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:120` (`element.addr` = pointer-to-fixed-array + exact `ValueId<usize>` index + matching `BoundsProofId`), `:121` (slice projection preserves carrier provenance), `:54`; design promise `reports/m8/BLOCKER_DESIGN.md:433-434` ("an `element.addr` base that came from `fatref.data`/`slice.element.addr` is bound to the originating carrier").
- **Evidence (compiled against the exact worktree sources):**
  - `PROBE nested element.addr OOB store: ACCEPTED` — `fatref.make` (carrier 0, len=param) → `fatref.data` → `element.addr` proof 0 (carrier 0, length = carrier length) → `bounds.check(999,1000)` proof 1, carrier `kNoValue` → **second** `element.addr` with proof 1 on the element pointer → `store u64`. The outer access is `base + 999*8` against a carrier of length 1 and is accepted.
  - `PROBE offset chain OOB store: ACCEPTED` — `fatref.data` → `ptr.offset.unsafe(data, 999)` → `element.addr` index 0 with the carrier-bound proof → store. Same root cause: identity is not propagated through pointer projections.
  - Controls: direct valid case `ACCEPTED`; direct wrong carrier `REJECTED: SSA element address carrier mismatch`; valid projection with overlong proof `REJECTED: SSA element address length mismatch`. The direct-round-10 case is indeed fixed; the chain is not.
- **Required fix:** propagate the originating carrier through every pointer-producing projection (`ElementAddr`, `PtrQualify`, `RefToRaw`, `PtrOffsetUnsafe`) and require the proof to name that carrier and its length for any base with a carrier origin; or reject `element.addr` when the base is not a fresh carrier projection. For offset chains, binding the proof to the carrier is the minimum (the offset itself is not checked by this IR).
- **Acceptance check:** both probes rejected with a clear diagnostic; a valid direct-projection fixture still accepted; new regression fixtures for the nested and offset chains; deleting the propagation/check branch turns the suite red.

### F2 — MAJOR — verifier out-of-bounds read / crash on a malformed carrier id
- **Where:** `src/ssa/typed.cpp:983` — `require(proof->length == function.fat_carriers[entry->second].length, ...)` indexes the vector with no range/canonicity check, while `findCarrier` (`src/ssa/typed.cpp:82-87`) exists and the `SliceElementAddr` branch (`:988-991`) validates the id *before* indexing.
- **Spec:** `03:120-121`; the verifier must reject malformed IR, not crash.
- **Evidence:** `FatrefData{carrier=999}` with an empty `fat_carriers` table plus a matching proof → `SIGSEGV`, rc 139; with `-D_GLIBCXX_ASSERTIONS` → abort at `stl_vector.h:1149 ... Assertion '__n < this->size()' failed`, rc 134. Also reachable with a non-canonical table (entry id ≠ index) whose size is smaller than the referenced id.
- **Required fix:** `const FatCarrier* carried = findCarrier(function, entry->second); require(carried != nullptr, "SSA element address carrier id out of range"); require(proof->length == carried->length, "SSA element address length mismatch");` (and/or record only canonical carriers in `pointer_carrier`).
- **Acceptance check:** the malformed-carrier probe exits 0 with a diagnostic under ASAN and UBSAN (no signal/abort); fixture added; suite green.

### F3 — MINOR — the F1 fixture is not valid IR, so the new length require is not independently pinned
- **Where:** `tests/unit/ssa_ir_test.cpp:2349-2389`; the `FatrefData` operand is `fn.parameters[0].value` (a FatRef **parameter**), which design §8 (`BLOCKER_DESIGN.md:435-438`) says has no carrier identity, so the function is already invalid and would be rejected at `src/ssa/typed.cpp:1711` (`carrier_identity`) with `"SSA fat-reference component extraction malformed"`.
- **Evidence:** mutation M1 (delete the length `require` at `:983-984`) → suite rc 134 with `unexpected diagnostic: expected 'element address length mismatch', got 'SSA fat-reference component extraction malformed'` (assert at `tests/unit/ssa_ir_test.cpp:102`); mutation M2 (no-op comparison `proof->length == proof->length`) produces the same mismatch. Deleting the require still makes the fixture throw — for a different reason — so only message precedence is pinned.
- **Required fix:** add a valid fixture: `FatrefMake`-produced data pointer, carrier length `Iconst 1`, `bounds.check(999,1000)`, `element.addr` with proof length 1000. That shape is rejected by the current code with `"SSA element address length mismatch"` (probe verified), and removing the require would make it accepted.
- **Acceptance check:** with the length require removed, the new fixture fails as "no throw" (not as a different message); suite green with the fix.

## Verified as fixed
- **Round-10 F2:** `src/ssa/typed.cpp:1077-1078` now gates on `!inst.results.empty()`; `checked_inst_type_lie` is rejected with `"SSA result type mismatch"`; deleting the central rule (M3) → `checked lie: ACCEPTED` and the suite goes red. Result-bearing instruction kinds (checked arithmetic `:1122-1140`, calls `:2060-2070`, etc.) have consistent result checks, and no `kNoValue`-results sentinel exists in the tree, so the widened rule causes no valid-IR false reject.
- **Round-10 F3:** `tests/unit/ssa_ir_test.cpp:2103` carrier length is now `Iconst 1`; `slice_bounds_length_mismatch` expects `"proof length mismatch"` as claimed.

## Open owner decision (unchanged, not waived)
`reports/m8/OWNER_BLOCKER_ROUND_7.md` remains **OPEN**: the typed IR has no allocation/global extent model, so the `slice.from.array`/`string.literal` extent requirements (`03:129`, `03:130`, `03:141`) cannot be proven; §8 (`BLOCKER_DESIGN.md:476-481`) records this as unverified. M8 must not be committed until the owner chooses option 1/2/3. This is an open decision, not the code verdict.

## Evidence I ran
- Integrity: `sha256sum -c reports/m8/M8.diff.sha256` → `reports/m8/M8.diff: OK`; recomputed `git diff HEAD -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/M8.diff.sha256' | sha256sum` = `0fb4ff9ebddb2a59dfd156d302a12df462c898fc84089bffdc24d33ef002699d` (matches recorded). Base `36e4df34f662`; change set staged (82 files, +10942/−2).
- Evidence table: `reports/m8/checks.tsv` 78/78 PASS, 0 FAIL; `reports/m8/test_counts.tsv` 9 configurations × 19/19, 100% passed; 80 logs under `reports/m8/logs/`. Note: `run_checks.sh` `diff-check` is only `git diff --cached --check` (whitespace), so the frozen-diff hash is verified separately (done above), not by the suite.
- Baseline build+run of `tests/unit/ssa_ir_test.cpp` against exact sources: green (rc 0).
- Mutation builds: M1 (delete length require), M2 (no-op length compare), M3 (delete central result-type rule) — each compiled from a copy of the exact `src/ssa/typed.cpp`; suite results reported above.
- Probes (scratch under `/home/debianuser/m8r11`, sources from the worktree): direct valid `element.addr`, direct wrong carrier, valid projection with overlong proof, nested `element.addr`, `ptr.offset.unsafe` chain, and out-of-range carrier (also under `_GLIBCXX_ASSERTIONS`).
- Files read: `reports/m8/CODE_REVIEW_REQUEST.md`, `FIXES_CODE_ROUND_11.md`, `REVIEW_CODE_ROUND_10.md`, `BLOCKER_DESIGN.md` §8, `OWNER_BLOCKER_ROUND_7.md`, `checks.tsv`, `test_counts.tsv`, `run_checks.sh`, `src/ssa/typed.cpp`, `include/langc/ssa/typed_ir.h`, `tests/unit/ssa_ir_test.cpp`, spec lines listed in the request, `SCOPE.md:511-524`.

No repository files were modified; all scratch work is under `/home/debianuser`.

Skipped: full 9-config rebuild here (relied on the recorded evidence + local single-config runs); the `slice.from.array`/`string.literal` extent gap was not re-judged — it remains the owner's decision.
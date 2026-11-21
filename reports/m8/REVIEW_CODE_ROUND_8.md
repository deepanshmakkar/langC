## M8 review — round 8

```
MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 1  MAJOR: 2  MINOR: 4
```

The eight round-7 fixes R7-1..R7-8 are present in the source and **six of them are pinned by a red mutation** (R7-1, R7-2 field, R7-3 fatref.data/slice, R7-4, R7-5, R7-6, R7-7 partial, R7-8 partial). The round-8 change set nevertheless introduces a soundness hole in the new bounds‑proof binding, and two of the claimed pins are not actually exercised.

### Diff / evidence integrity (verified, not trusted)

- `sha256sum -c reports/m8/M8.diff.sha256` → `reports/m8/M8.diff: OK`; `git diff HEAD -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/M8.diff.sha256' | sha256sum` → `b676dd637710d08009d6649d99440a185ffe23646083217005cc452eeba225c0`, identical to `sha256sum reports/m8/M8.diff`. `git status` shows only the staged M8 files.
- `reports/m8/checks.tsv`: 78 rows, 78 `PASS`, 0 `FAIL`; `reports/m8/test_counts.tsv`: 9 configurations × 19 `100% tests passed`; `reports/m8/logs/` has 80 files (incl. `ssa-ir-tests{,-asan,-ubsan,-asan-ubsan}.log`). The debug binary runs silent rc=0; `-UNDEBUG` on `langc_ssa_ir_tests` (CMakeLists.txt:230) keeps asserts live in `-DNDEBUG` release presets, so the release ctests do exercise the negative fixtures.
- Caveat: `run_checks.sh`'s final `diff-check` is `git diff --cached --check` (staged only). I verified the worktree diff separately above; it matches.
- I did not rebuild all 9 configurations (cost). I did build the debug tree and compile/link probes directly against the reviewed sources; `src/ssa/typed.cpp` hash `8b4ff46a…`, `tests/unit/ssa_ir_test.cpp` hash `8bfbd1d5…` match the worktree.

### Findings

**M8-R8-1 — CRITICAL — slice bounds proof length is never tied to the slice's own length**
`src/ssa/typed.cpp:944-965` (SliceElementAddr branch at 961‑965).
Spec 03:104-105 (element address requires a dominating bounds proof), 03:129 (`slice.element.addr` = index + `BoundsProofId` over the slice length N). The verifier requires `proof->index == inst.operands[1]`, `proof->base_token`, and `proof->carrier == inst.carrier`, but never `proof->length` vs `carrier->length` — even though `carrier->length` is a value id in the same IR. A `bounds.check(index, anything)` therefore authorizes any index.
Evidence (probe against the reviewed source): carrier length `Iconst 1`, `proof.length Iconst 1000`, index `Iconst 999` → `verify()` ACCEPTED (`probe_rc=0`). Adding `require(proof->length == bc->length, "SSA slice bounds proof length mismatch")` rejects it while the full suite stays green (`fix_rc=0`).
Required fix: in the SliceElementAddr proof branch resolve `findCarrier(function, inst.carrier)` and require `proof->length == carrier->length`.
Acceptance: a negative fixture (index 999, bound 1000, carrier length 1) is rejected with that diagnostic; the positive slice fixture (proof length == carrier length) still verifies; removing the new require turns the suite red.

**M8-R8-2 — MAJOR — projections are not tied to the operand's carrier identity**
`src/ssa/typed.cpp:1350-1362` (SliceElementAddr), `1665-1678` (FatrefData/Length).
Spec 03:128 (every `FatRefValue` carries a `CarrierId`; descriptor identity), 03:129. The type pin only compares element type + mutability, so two carriers of the same type are interchangeable.
Evidence: PROBE_B (operand fatref from carrier 0, length 1; `inst.carrier` 1, length 5; index 3) ACCEPTED; PROBE_D (fatref.data operand carrier 0, `inst.carrier` 1, same element type) ACCEPTED. A produced-carrier map (`FatrefMake/FatrefLoad/SliceFromArray/StringLiteral` result → `inst.carrier`) plus `produced_carrier[operands[0]] == inst.carrier` rejects both, suite still rc=0.
Required fix: add the produced-carrier pin for FatrefData/FatrefLength/SliceElementAddr; for fatref-typed parameters (no producer) either reject these ops on unbound values or record the residual limit in BLOCKER_DESIGN §8/TRACEABILITY (no per-value carrier exists in `Function`).
Acceptance: both probes rejected; existing positive fatref tests stay green; removing the pin turns the suite red.

**M8-R8-3 — MAJOR — `element_addr_const_to_mut` passes for the wrong reason; the R7-2 element constness fix is untested**
`tests/unit/ssa_ir_test.cpp:1847-1856`; diagnostic at `src/ssa/typed.cpp:957`.
Spec 03:104-106 (only `*mut T → *const T` weakening). The fixture builds an `ElementAddr` with no bounds proof, so `verify` throws `"SSA element address lacks bounds proof"` — text that contains the expected substring `"element address"`. Mutation of the constness clause `(!inst.type->mutable_qualifier || operand_type(0).mutable_qualifier)` → `true` leaves the suite **green** (M2b rc=0); the field counterpart M2a is red.
Required fix: give the fixture a dominating `bounds.check`/`BoundsProof` (as the slice fixture does) so it reaches the qualifier check, or add a second fixture with a valid proof.
Acceptance: with the proof added, the M2b mutation turns the suite red and the DIAG shows `"SSA element address malformed"`.

**M8-R8-4 — MINOR — `fatref.length` has no operand type pin, contrary to the round-8 claim**
`src/ssa/typed.cpp:1677`; claim in `reports/m8/FIXES_CODE_ROUND_8.md` (R7-3 paragraph says fatref.data/**fatref.length**/slice.element.addr pin the operand). Spec 03:128/03:105.
Evidence: PROBE_C (operand `&[u64]`, `inst.carrier` `&[i32]`) ACCEPTED. Adding `sameType(operand_type(0), *fat_reference(carrier->element, carrier->mutable_reference))` rejects it, suite green.
Required fix: add the pin (and correct the fix record). Acceptance: probe rejected; mutation removing the pin turns the suite red (needs a fixture).

**M8-R8-5 — MINOR — new `proof->carrier == inst.carrier` check is unexercised**
`src/ssa/typed.cpp:963-964`. Mutation removing it stays green (M3c rc=0); `slice_element_addr_fatref_mismatch` is caught earlier by the type pin at 1360‑1361.
Required fix: fixture with matching element type/mutability but a proof for a different carrier → `"SSA slice bounds proof carrier mismatch"`. Acceptance: mutation M3c red.

**M8-R8-6 — MINOR — `string.literal` Iconst-length check is unexercised**
`src/ssa/typed.cpp:1710`; the only string fixture is `string_non_global_data` (`tests/unit/ssa_ir_test.cpp:2026`). Mutation removing the Iconst requirement stays green (M7c rc=0).
Required fix: fixture with `global.addr` data and a non-constant length → `"SSA string literal malformed"`. Acceptance: mutation M7c red.

**M8-R8-7 — MINOR — `PtrReinterpretUnsafe` still accepts a null-pointee operand**
`src/ssa/typed.cpp:1235-1238` requires only `inst.type->pointee`; the operand may be `ptr(none)`. Spec 03:124 (source pointees must be sized v1 or unit). The `reinterpret_missing_pointee` fixture (`tests/unit/ssa_ir_test.cpp:2045`) leaves both sides null, so no test covers an operand-only null pointee; no other check rejects it. Required fix: require the operand pointee non-null (unit allowed). Acceptance: operand `ptr(none)` + result `ptr<u8>` rejected; positive reinterpret tests green.

### R7-1..R7-8 status (mutation evidence, pristine source)

| Fix | Status | Evidence |
|---|---|---|
| R7-1 writes through `*const` | **verified** | `require_write_place` at `src/ssa/typed.cpp:1036-1039`; 9 fixtures hit `"SSA write to a const-qualified place"`; M1 red |
| R7-2 field/element addr constness | field **verified**, element **unpinned** | M2a red; M2b green → M8-R8-3 |
| R7-3 fatref projection pins | data/slice **verified**, length **missing** | M3b, M3a red; M3c green → R8-5; PROBE_C → R8-4 |
| R7-4 join type_conflict | **verified** | `provenance.cpp:99-105,144-145,1189-1195`; M4 red |
| R7-5 ptr.offset constness | **verified** | `typed.cpp:1371`; M5 red |
| R7-6 slot-type diagnostic | **verified** | `typed.cpp:1643`; `descriptor_load_slot_mutability` hits `"slot type mismatch"`; M6 red (later descriptor check also catches it) |
| R7-7 slice/string shape pins | slice + string-global **verified**, string-Iconst **untested** | M7a, M7b red; M7c green → R8-6 |
| R7-8 reinterpret diagnostic | diagnostic + result pointee **verified**, operand pointee missing | M8 red; see R8-7 |

### OWNER_BLOCKER judgement (slice/string extents)

The blocker is **genuine for source-object extents**: `include/langc/ssa/typed_ir.h` has no array `Type::Kind`, `FatCarrier` has no extent, and `Function` has no allocation-size table or global symbol table; `slice.from.array`'s `N` and `string.literal`'s byte length therefore cannot be checked against the source object. The implemented substitutes (Iconst length, carrier data/length equality, `global.addr` origin) are the maximum decidable there.

It is **not** a blocker for R8-1/R8-2/R8-4: `carrier.length` is a value id, and producers name `inst.carrier`, so both relationships are decidable without any model extension. Those are ordinary in-scope defects, and the verdict is NEEDS_CHANGES, not OWNER_BLOCKER. The owner decision on extents remains open and must not be waived.

### Evidence I ran

- Diff hash check and worktree-diff hash comparison (both `b676dd63…`); `git status` review.
- Debug build and run of `langc_ssa_ir_tests` (rc=0); direct compile/link of the test TU against `src/ssa/typed.cpp` (`clang++ -std=c++20 -Werror …`, repo `build/debug/*.a`), 22/22 test functions green.
- 4 scratch probes (PROBE_A/B/C/D) against the exact reviewed hashes: all accepted on pristine, all rejected after F1/F2/F3 fixes with suite rc=0.
- 13 mutations (M1, M2a/b, M3a/b/c, M4, M5, M6, M7a/b/c, M8) with intended-diagnostic capture for every new negative fixture (the `element_addr_const_to_mut` mismatch surfaced this way).

No repository file was modified; all scratch work was under `/dev/shm` (environment resets scratch between tool calls).

Skipped: full 9-configuration rebuild and the fuzz/CLI checks in `run_checks.sh`; I relied on the stored logs plus the debug and clang-based builds above. Risk if wrong: the asan/ubsan ctests could hide an additional failure, but they do not affect the findings, which reproduce on the debug build.
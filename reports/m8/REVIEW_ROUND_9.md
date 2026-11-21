I'll start by reading the project instructions and scope, then verify the artifact.MILESTONE: M8
VERDICT: **NEEDS_CHANGES**
CRITICAL: 2  MAJOR: 4  MINOR: 1
FINDINGS: R8-01, R8-02, R8-03, R8-06, R8-07, R8-08, R8-09
PASS: R8-04, R8-05

**Identity / integrity**
- `reports/m8/M8.diff` sha256 `55eda27c510365fab066979abf4e81579bdba2d14c54e698704e7966db575b19`; matches `reports/m8/diff.sha256`.
- Staged tree excluding `reports/m8/M8.diff` and `reports/m8/diff.sha256`: 410099 bytes, same sha256.
- HEAD `36e4df34f662f26f693886523479bdc1a871476c`; 108 staged files; 0 unstaged, 0 untracked. No repo edits made; probes ran in `/home/debianuser/review_scratch`.
- Driver wiring confirmed: `src/driver/main.cpp:206` `fromSsa(*compilation.ssa)`, `:207` `typed_ssa::verify(typed)`.

**Gate evidence**
- `reports/m8/checks.tsv`: 78/78 PASS; `reports/m8/run_checks.out`: `M8 checks: 0 failure(s)`; `reports/m8/test_counts.tsv`: 9 configurations × 19/19 tests.
- Independent Debug scratch build: 56/56 targets; `langc_ssa_ir_tests` exit 0. `ctest` 16/19; the 3 failures were environmental (repo mounted read-only, tests write `${repo}/.tmp`) and passed when rerun with writable temp: version PASS, M4 e2e 57 checks/0 failures, M4 differential 9 checks/0 failures.

**Findings**

**R8-01 — CRITICAL — descriptor/GEP model remains unsound** (`src/ssa/typed.cpp:1371-1381, 977-1015, 1035-1038, 1490-1500, 1502-1515`; `include/langc/ssa/typed_ir.h:271`; spec 03:128-130, 03:233)
- A4 `*i32` slot is now rejected (`SSA fatref.store malformed`), and direct `*FatRef` memcpy is rejected (`SSA memory intrinsic malformed or copies a live descriptor`).
- A5 bypass: `ptr.reinterpret.unsafe` to `*u8`, then `memcpy`, then `fatref.load` through the original slot is **accepted**. The memcpy check rejects only static pointee kind `FatRef`; it does not reject unknown/aliasing pointees or invalidate descriptors.
- A6: same slot, `fatref.store` carrier0, `fatref.store` carrier1, `fatref.load` carrier0 in one block is **accepted**: per-block walk uses `initialized_carriers.insert(...)` at `:1514` without erasing other carriers (the fixpoint at `:1014` does erase, the walk does not).
- A6b: `fatref.load` result `FatRef<u8>` after storing carrier0 `<i32>` is **accepted**; `FatrefLoad` checks only `result.kind == FatRef`, not element/mutability.
- A7: entry-block load before any store is **accepted** when a backedge from block1 supplies `descriptor_in[entry]`; the entry block is not excluded from the predecessor join.
- Unknown calls do not invalidate descriptors; `Memcpy/Memmove/Memset` only get count/type checks at `:1035-1038`; `copy_transfer` is unused; no 8-byte alignment/16-byte descriptor layout check.
- Acceptance: A4/A5/A5-reinterpret/A6/A6b/A7/unknown-call all reject; positive descriptor uses still verify.

**R8-02 — CRITICAL — enum payload proof is not a matching-variant proof** (`src/ssa/typed.cpp:1461-1472`, proof validation `:868-903`; spec 03:62/109/116)
- Dominance is now checked (`dominates(proof.block, block.id)`); a payload in a non-dominating trap block is rejected.
- H1: `enum.payload` in a bounds-proof success block with **only a `BoundsProof`**, no `enum.make`/`enum.tag`, is **accepted**. `EnumPayload` reuses `BoundsProof`; the proof loop forces `GuardKind::Bounds` and a real `bounds.check`. There is no variant/tag agreement.
- Conversely, a legitimate enum payload without a bounds guard is rejected. This is both unsound and over-constrained.
- Acceptance: payload without dominating matching-variant `enum.tag`/`enum.make` rejects; valid matching-variant payload verifies.

**R8-03 — MAJOR — aggregate/enum operand model incomplete** (`src/ssa/typed.cpp:1403-1472`; spec 03:109, 03:229, 03:233)
- `EnumPayload` still has `hasOneResult` unconditionally (`:1467`): unit payload with a result is **accepted**.
- Extra operands accepted: `enum.tag` (no count check, `:1454-1459`), `extractvalue` (no count check, `:1444-1452`), `insertvalue` (`>=2`, `:1434-1442`), `enum.payload` (no count check).
- `enum.make` variant 1 with no payload operands is **accepted** (`:1427-1433` only requires pointer-to-Aggregate).
- `AggregateMake` pointer/field-count/field-type model is fixed and a positive case verifies; `AggregateCopy/Move` still only require two same-type pointers — no fresh destination, `Copy`, non-overlap, ownership, or copy-vs-move distinction.
- Acceptance: exact operand counts; unit payload returns no value; enum variant/payload arity; copy/move destination/overlap/ownership checks.

**R8-06 — MAJOR — constructSsa/renameValues still incorrect** (`src/ssa/typed.cpp:1600-1651, 1857-1910`; spec SSA construction/destruction, M8 gate)
- Simple diamond now works: block3 use = phi 4.
- Loop probe `defs {0,2}`: block2 add operands print `{5,5}`, `def2=1`, `phi=5`, block3 use `5` — the body use after the definition (and the defining instruction's own operand) was rewritten to the loop phi. This is a wrong global rewrite, not edge-specific renaming.
- Phi incoming (`:1600-1627`) only accepts a phi of the exact predecessor or a definition in that exact block; ordinary multi-block definitions throw `SSA phi has no value for predecessor`.
- `renameValues` (`:1857-1910`) still returns `(block,name)` pairs with `value = definitions.size()` (`:1889`) and never mutates `function.values` or operands — metadata only.
- Acceptance: diamond/loop/irreducible renaming tests with correct def/use order; `renameValues` produces values and rewrites operands.

**R8-07 — MAJOR — sret/FatRef returns and environment** (`src/ssa/typed.cpp:769-783, 1397-1402, 1760-1819`; spec 03:137/180/233)
- Valid aggregate sret call (callee returns aggregate, caller passes sret pointer, environment i32) is **rejected** with `SSA call result missing`: `:1397-1402` only permits scalar/Unit/Never results, while `:1815-1819` requires Unit/Never when no SSA result exists. Aggregate/FatRef-returning calls are unsatisfiable.
- FatRef-returning `Ret` with no value is rejected at `:781-783` (only Unit/Aggregate allowed), though spec 03:180 allows the hidden-sret form.
- `environment` is only range-checked at `:1803-1805`; no pointer/type/capability/convention validation.
- Scalar-sret rejection now works.
- Acceptance: valid aggregate and FatRef sret calls verify; scalar sret rejects; environment type/capability checked.

**R8-08 — MAJOR — tests do not cover the normative cases** (`tests/unit/ssa_ir_test.cpp:477-595, 610-650`; `CMakeLists.txt:226-230`; gate 08)
- `testRemainingOpcodeFamilies` is one negative catalogue: `:561` `EnumPayload` without a proof, `:562` `Memcpy`, `:574-594` unsafe ops set `MayTrap` then `assert(threw)`. The throw can come from effect mismatch, so enum/aggregate/memcpy semantics are not isolated or positively tested.
- No positive coverage for enum payload/dominance, unit payload, sret, descriptor A4-A7, unknown-call invalidation, unreachable descriptor join, dead-cycle dominance, or `constructSsa`/`renameValues`.
- `testSourcePipelineAdapter` (`:610-650`) only covers a scalar parameter return and a division.
- `-UNDEBUG` keeps asserts active, so the negative tests are not vacuous; the gap is coverage, not assertion mode.
- Acceptance: each probe above has a positive/negative test that fails before the fix and passes after.

**R8-09 — MINOR — docs/ledger** (`PROJECT_LEDGER.md:92`; `reports/m8/M8_IMPLEMENTATION.md:39`)
- Ledger still cites missing `reports/m8/REVIEW_ROUND_6.md`.
- `M8_IMPLEMENTATION.md:39` claims `renameValues` supplies versioned analysis definitions; false.
- `FIXES_ROUND_8.md` itself admits R8-06/07/08 incomplete.

**R8-04/R8-05 — PASS**
- Reachable uninitialized descriptor branch now rejects (`SSA fatref.load malformed or uninitialized descriptor`); unreachable empty predecessor accepted. (An earlier “accept” probe was flawed: both branches carried the store.)
- Dead-cycle dominance now accepts; cross-component dead use rejects `SSA value used outside its dominator`. An unreachable predecessor that stores a different carrier is rejected as cross-component use, which is consistent with spec 03:189.

**Verdict rationale:** the gate reports are green, but the independent probes reproduce normative verifier gaps (descriptor alias/memcpy/type/entry handling, enum variant proof, aggregate/enum operand shapes, sret/ret). These are ordinary M8 implementation and test defects within the approved scope, so `NEEDS_CHANGES`, not `OWNER_BLOCKER`.

Skipped: full 9-config rebuild (used the committed gate logs plus independent Debug build/ctest); no review file written because the repo is read-only. Risk: probe evidence is from scratch binaries not saved in the repo; the exact commands/messages are reported above.
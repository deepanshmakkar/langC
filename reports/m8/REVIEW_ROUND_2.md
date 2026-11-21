I'll start by establishing the repository state and reading the normative/context documents.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 12  MINOR: 4
FINDINGS: M8-R2-01 … M8-R2-18
EVIDENCE: `reports/m8/M8.diff`, `reports/m8/checks.tsv`, `reports/m8/test_counts.tsv`, `reports/m8/logs/ctest-*.log`, `reports/m8/run_checks.out`, `reports/m8/M8_IMPLEMENTATION.md`, `reports/m8/TRACEABILITY.md`, `src/ssa/typed.cpp`, `include/langc/ssa/typed_ir.h`, `src/driver/main.cpp`, `tests/unit/ssa_ir_test.cpp`

## Independent verification performed

- Staged artifact hash equals `4bd5731d4b0f7e4dd075dd302ea0a199ae46e4ce45c26947e9c0162a61bb7c21`; `reports/m8/M8.diff` is 282,014 bytes and hashes identically. The staged diff excluding `reports/m8/M8.diff` and `reports/m8/diff.sha256` produces the same hash.
- `git diff --cached --check` exits 0. `git diff --quiet` exits 0: index and worktree match. `HEAD` is `36e4df34f662`; M8 is not committed and no M9 work is present.
- `cmake --build --preset debug` exits 0 with `ninja: no work to do`. `build/debug/langc_ssa_ir_tests` exits 0 with no output.
- Independent `ctest --preset debug` could not complete because the build tree is read-only to this review: `Cannot open file for write: build/debug/Testing/Temporary/LastTest.log.tmp`. This is an evidence-environment limitation, not a product failure. I inspected the existing per-configuration logs instead: all nine report `100% tests passed, 0 tests failed out of 19`. `reports/m8/checks.tsv` has 50 PASS rows; `test_counts.tsv` has nine configurations × 19/19.
- I did not rely on `reports/m8/run_checks.out`. It is stale and truncated: mtime 14:01, ending at `configure-clang-asan-ubsan`, while `checks.tsv` and the test logs are mtime 14:32.
- I did not modify the repository or create any repository files.

The owner amendment is present in `SCOPE.md §12:502-520` and the ledger. The remaining findings are ordinary in-scope defects, not owner decisions; no `OWNER_BLOCKER` is warranted.

---

## Round-1 closure check

Several round-1 items are genuinely addressed in the current tree:

- Explicit `BoundsProof` binding, dominance and non-speculative-use checks exist around `src/ssa/typed.cpp:809-886`.
- `ineg.checked` is present in the opcode handling (`src/ssa/typed.cpp:108-130`) and source adaptation no longer silently uses unchecked arithmetic for it.
- Indirect-call and aggregate/unit result-shape rejection paths exist (`src/ssa/typed.cpp:656-663`, `:800-805`, `:1407-1410`).
- The driver is wired through `typed_ssa::fromSsa` and `typed_ssa::verify` at `src/driver/main.cpp:203-207`; there is no second parallel SSA pipeline.

However, the following round-1 defects remain independently reproducible: unit-call results, cross-component unreachable dominance, fat-reference state/pairing, invalid opcode/type shapes, incomplete SSA construction, phi liveness, unproven call effects, duplicate-edge/critical-edge repair, and unsupported implementation/traceability claims.

---

## CRITICAL

### M8-R2-01 — A valid source unit call crashes the typed-SSA pipeline

**File:** `src/ssa/typed.cpp:1649`, with the unchecked access at `src/ssa/typed.cpp:1407-1410`
**Also:** `src/driver/main.cpp:203-207`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:29` (“unit has no SSA value”), `:71`; `SCOPE.md §12:506-509`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:64-68`

`fromSsa` unconditionally executes:

```cpp
inst.results = {source_inst.dest};
```

for every source instruction. For a unit-returning call, `source_inst.dest` is `kNoValue`. `verify(const Program&)` then unconditionally indexes:

```cpp
if (!inst.results.empty())
    require(sameType(*function.values[inst.results.front()], *signature->result), ...);
```

with no bounds check, so `function.values[kNoValue]` is accessed.

Evidence:

```text
printf 'fn helper() -> unit { }\nfn main() -> i32 { helper(); 0 }\n' \
  | build/debug/langc check /dev/stdin
```

Result: `Segmentation fault`, exit 139.

The same input under `build/asan/langc` produces:

```text
ERROR: AddressSanitizer: heap-use-after-free
READ of size 8 ...
#0 ... verify(langc::typed_ssa::Program const&) src/ssa/typed.cpp:1409
#1 ... compile_file src/driver/main.cpp:207
```

`fn main() -> unit { helper(); }` also crashes. This directly contradicts `M8_IMPLEMENTATION.md:26-29`, which claims every accepted source function is adapted and verified.

**Correction:** Set `inst.results` only when `source_inst.dest != kNoValue`. In `verify(Program)`, require every result index to be `< function.values.size()` and explicitly reject `kNoValue`. Add source-level regression tests for unit-returning calls, including an ASAN run.

**Acceptance:** The input above exits 0 with no diagnostic and no ASAN report; `fn main() -> unit { helper(); }` verifies; a malformed instruction with `kNoValue` in `results` is rejected, not read out of bounds.

---

### M8-R2-02 — Verifier accepts cross-component unreachable dominance

**File:** `src/ssa/typed.cpp:579-586`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:189`

The dominance query returns:

```cpp
if (!cfg.reachable[use_block])
    return !cfg.reachable[definition];
```

This treats any definition in any unreachable block as dominating any use in any other unreachable block. `analyzeCfg` computes dominators only for entry-reachable blocks (`src/ssa/typed.cpp:296-324`); there is no synthetic root per unreachable component.

I verified this with an out-of-tree probe linked against `build/debug/liblangc_ssa.a`: an entry block with two separate unreachable components, where a value defined in component A is returned from component B. `typed_ssa::verify(fn)` printed `ACCEPTED`.

This violates the normative rule:

> For unreachable components, dominator analysis adds a synthetic root edge to each component not reachable from entry; no definition in one disconnected component can dominate another.

**Correction:** Either compute dominators per unreachable component with synthetic roots, or return false unless definition and use belong to the same unreachable component. Add a negative fixture with two disconnected components.

**Acceptance:** The disconnected-use fixture is rejected with a dominance diagnostic; a valid use within one unreachable component remains accepted.

---

## MAJOR

### M8-R2-03 — `slice.element.addr` has the wrong operand contract and no FatRef/proof check

**File:** `src/ssa/typed.cpp:1164-1172`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:121`, `:233`

The implementation handles both `ElementAddr` and `SliceElementAddr` in one branch and requires:

```cpp
operand_type(0).kind == Type::Kind::Pointer
```

Spec 03:121 defines `slice.element.addr` as taking a `FatRefValue`, not a `Pointer`. The branch also does not require the carrier to match the FatRef, does not require a dominating `BoundsProof`, and does not check element type/mutability. A valid fat-reference slice element address is rejected, while an invalid raw pointer is accepted.

**Correction:** Split the two opcodes. For `SliceElementAddr`, require a `FatRef` operand, a matching carrier, an exact `usize` index, result `ptr<T,q>` consistent with the carrier element/mutability, and a `BoundsProof` for the same carrier. Add positive and negative fixtures.

**Acceptance:** A valid fat-reference slice element address verifies; a raw-pointer operand, mismatched carrier, or missing/non-dominating proof is rejected.

---

### M8-R2-04 — Fat-reference descriptor state and pairing are not actually verified

**Files:** `include/langc/ssa/typed_ir.h:243-245`; `src/ssa/typed.cpp:1238-1295`, `:842-876`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:122-129`, `:233`

The carrier defaults to initialized:

```cpp
std::uint32_t region = kNoValue;
std::vector<std::uint32_t> loans;
bool descriptor_initialized = true;
```

There is no store-to-initialized transition. `FatrefLoad` at `:1249-1256` only checks the default-true flag. `FatrefStore` at `:1258-1267` never updates descriptor state and does not check the 16-byte layout, 8-byte alignment, slot metadata, mutability, `copy_transfer`, source carrier, or destination carrier.

`FatrefData`/`FatrefLength` at `:1269-1279` do not require the operand to be a FatRef or the carrier’s data/length value. `SliceFromArray`/`StringLiteral` at `:1281-1295` only check shape, carrier presence, and `is_string`. `FatrefMake` at `:1238-1246` does not require the result type to agree with the carrier’s element/mutability. `region` and `loans` are never read by the verifier. `carrier_data_defined` is populated at `:842-876` and then discarded.

The existing test at `tests/unit/ssa_ir_test.cpp:398-425` builds two carriers with `descriptor_initialized = true` and then loads/data-extracts; it never tests load-before-store, wrong carrier, or byte-copy.

**Correction:** Model descriptor state per carrier; initialize it only on a valid store; require initialized state on load; validate pointee/layout/region/loan/mutability/alignment and source/destination carrier pairing; reject byte-copy of a live descriptor; use or remove the dead metadata. Add negative fixtures for each case.

**Acceptance:** Load-before-store, wrong carrier/type, mutability mismatch, region/loan mismatch, and descriptor byte-copy are rejected; a valid store/load pair and pair merge verify.

---

### M8-R2-05 — The source adapter fabricates semantics rather than representing accepted source operations

**File:** `src/ssa/typed.cpp:1661-1699`, `:1738-1756`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:29`, `:32`, `:75`, `:158`; `SCOPE.md §12:506-509`

The adapter maps accepted source operations to unrelated typed instructions:

- Negation becomes `CallDirect "__langc_ineg"` at `:1661-1667`.
- Division/remainder become `CallDirect "__langc_sdiv"/"__langc_srem"` at `:1677-1680`.
- Casts become `IaddWrap` with operands `{lhs, lhs}` at `:1693-1699`.

No checked-negation guard, division trap, or cast semantics are represented in the typed IR that `verify(Program)` checks. `verify(Program)` verifies the synthetic call/instruction, not the source semantics. The adapter also appends fake identity functions at `:1738-1756`.

The only adapter test at `tests/unit/ssa_ir_test.cpp:598-644` uses a synthetic i32 division program and does not assert that checked operations, traps, or casts are represented.

**Correction:** Either lower checked negation/division/cast into faithful typed guards/traps/operations, or make unsupported source operations an explicit adapter rejection. Do not fabricate identity intrinsics or no-op casts that make the projection appear verified.

**Acceptance:** Source division by a possibly-zero value produces a typed `DivisionByZero` proof/guard, signed minimum/-1 produces `DivisionOverflow`, negation is checked, and casts preserve source/destination widths; no fake intrinsic functions are required for a valid source program.

---

### M8-R2-06 — Verifier accepts invalid opcode/type/address/memory shapes

**Files:** `src/ssa/typed.cpp:1040-1046`, `:1083-1094`, `:1069-1081`, `:1142-1149`, `:1151-1162`, `:1205-1211`, `:1226-1236`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:95`, `:99`, `:107`, `:109-116`, `:117-119`, `:134-135`, `:226-233`

Concrete gaps:

- `char.icmp` accepts every integer predicate via `isIntegerPredicate`, including `Slt/Sle/Sgt/Sge`; spec 03:95 allows only `eq/ne/ult/ule/ugt/uge`.
- `sext`/`zext` use `integerWidth(result) >= integerWidth(operand)`, and `trunc` uses `<=`, so same-width no-op casts are accepted; spec 03:99 requires strict extension/truncation.
- `ptr.to.int.unsafe` / `int.to.ptr.unsafe` accept any 32- or 64-bit integer, not only `usize`; spec 03:107.
- `stack.addr` ignores operands; `global.addr` only checks non-empty operands; `fn.addr` only checks the result is a Function; spec 03:117-119 requires object/global/function symbols.
- `field.addr` permits a non-aggregate base; spec 03:119 requires a pointer-to-struct plus field ID.
- `memcpy`/`memmove`/`memset` only require `operands.size() >= 3`; no pointer types, `usize` count, alignment, or overlap checks; spec 03:134-135.
- Aggregate/enum make/read checks at `:1226-1236` are shape-only; spec 03:109-116 requires layout, field, variant, and payload agreement.

The test suite codifies several of these invalid forms as positive cases: `tests/unit/ssa_ir_test.cpp:503-519` uses `CharIcmp` with `Slt`, `Sext i32->i32`, `Trunc i32->i32`, and `IntToPtrUnsafe` from `u32`; `:525-528` uses malformed stack/global/function addresses; `:535-555` uses malformed aggregate/memory operations; `:578` asserts the block did not throw.

**Correction:** Enforce exact cast widths, predicate sets, `usize` conversion rules, pointer/alignment/overlap/count contracts, symbol/object references, and field/variant payload rules. Replace the invalid positive cases with valid fixtures and separate negative assertions.

**Acceptance:** Each malformed case above throws a verifier error; each valid counterpart still verifies.

---

### M8-R2-07 — SSA construction is incomplete: phis are never inserted and uses are never renamed

**File:** `src/ssa/typed.cpp:1422-1450`, `:1452-1505`; `include/langc/ssa/typed_ir.h:357-360`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:325`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:64-68`; `SCOPE.md §12:513-515`

`placePhis` only computes/returns placements. `renameValues` only collects `(block, name)` definitions and never rewrites instruction operands, inserts phi nodes, or versions values along the dominator tree. `M8_IMPLEMENTATION.md:37-39` and `TRACEABILITY.md:27-29` explicitly admit that source-facing rewriting is deferred.

The M8 gate requires SSA construction as part of the engine, not only an analysis helper. The owner amendment says normative CFG/dominator/liveness/phi construction requirements are preserved.

**Correction:** Implement a construction pass that inserts phi nodes at the computed dominance-frontier placements and renames all uses over the dominator tree. If this is intentionally outside M8, obtain an explicit owner scope change; it cannot be silently deferred while claiming a complete engine.

**Acceptance:** A diamond, a loop, and an irreducible CFG constructed through the pass contain the expected phis and versioned uses, and the resulting function verifies.

---

### M8-R2-08 — Phi liveness is computed on the phi block rather than incoming edges

**File:** `src/ssa/typed.cpp:435-443`, `:458-500`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:32`

The implementation adds every `phi.incoming` value to `uses[block.id]` of the phi’s block:

```cpp
for (const auto& phi : block.phis)
    for (const auto& incoming : phi.incoming)
        uses[block.id].push_back(incoming.value);
```

Live-in/live-out are then derived from successor `live_in`. Standard edge liveness requires each phi operand to be live-out at its corresponding predecessor and not spuriously live-in at the merge block.

`tests/unit/ssa_ir_test.cpp:585-596` only checks a parameter and a dead value; it does not test phi operands.

**Correction:** Add phi operand uses to the predecessor’s `live_out` for the incoming edge, with the definition checked against that predecessor. Add diamond and loop phi tests.

**Acceptance:** Each phi input is live-out at its predecessor; a phi input is not live-in at the merge block unless separately used there.

---

### M8-R2-09 — Call effect summaries can be arbitrary without proof

**File:** `src/ssa/typed.cpp:673-687`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:207`

For direct/indirect calls, the verifier only checks that no unknown bits are present:

```cpp
require((inst.effects & ~Effect::All) == 0, ...);
```

A call may therefore declare `Effect::None` with no `MayTrap`, even when no verified intrinsic or whole-program function summary supports that claim. Spec 03:207 requires an unproven call to be `ReadMemory | WriteMemory | MayTrap | UnknownExternal`; refinement requires a verified compiler-known intrinsic or a user function analyzed under whole-program visibility.

`fromSsa` happens to use the full mask at `src/ssa/typed.cpp:1690-1691,1702-1705`, but the verifier itself accepts a narrower forged summary, and there is no negative test.

**Correction:** Require the full conservative effect set unless a verified summary is attached and validated against the callee body/signature. Add a negative test where a pure-marked call targets an effectful function.

**Acceptance:** A call to an effectful function marked `None` or missing `MayTrap` is rejected; a verified intrinsic/summary is accepted.

---

### M8-R2-10 — Typed model omits normative type and instruction metadata

**Files:** `include/langc/ssa/typed_ir.h:18-44`, `:243-245`, `:250-273`, `:282-296`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:29-33`, `:41`, `:54`, `:65`, `:122-133`, `:180`, `:226-233`

The type model has only `I32/U8/U32/U64/Usize` plus scalar/pointer/FatRef/Aggregate/Function kinds. It omits arrays, tuples, structs with layout, enum variants, borrow/reference types, region IDs, and loan IDs. There is no alignment or alias metadata. `sret`, `environment`, `source_carrier`, `destination_carrier`, and `copy_transfer` fields exist on instructions but are never read by the verifier; `region` and `loans` are similarly unread.

This makes it impossible for the verifier to enforce spec 03:122-133, 03:180, and 03:226-233 for descriptor layout, region/loan compatibility, sret/environment, alignment/alias, and aggregate layout.

**Correction:** Add the missing type families and metadata and enforce the corresponding verifier rules, or obtain an explicit owner scope reduction. Do not leave declared fields unverified while documenting a complete model.

**Acceptance:** Fixtures covering region/loan compatibility, sret, environment, alignment, aggregate layout, and borrow types either verify correctly or are explicitly rejected by documented scope.

---

### M8-R2-11 — Critical-edge splitting mishandles duplicate predecessor edges and phi inputs

**File:** `src/ssa/typed.cpp:1304-1364`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:186-187`, `:226-228`

When a source with multiple successors targets a block with multiple predecessors, the code redirects all matching phi inputs to one new block. `analyzeCfg` (`src/ssa/typed.cpp:296-310`) does not canonicalize duplicate successor edges. If a source has duplicate edges to the target, multiple phi inputs collapse into one predecessor, producing duplicate phi edges and duplicate predecessor entries rather than one canonical edge.

`testCriticalEdgeSplitting` only exercises a simple CFG (`tests/unit/ssa_ir_test.cpp:449-462`).

**Correction:** Canonicalize duplicate CFG edges before constructing phi inputs, or represent edge identity explicitly. Reject duplicate phi edges and duplicate predecessor entries. Add a duplicate-edge fixture.

**Acceptance:** A CFG with duplicate source→target edges still has one canonical predecessor edge and one phi input; `verify` does not accept duplicate phi edges.

---

### M8-R2-12 — Fake intrinsic function names collide with valid source function names

**File:** `src/ssa/typed.cpp:1738-1756`, `:1367-1370`
**Spec:** `SCOPE.md §12:506-509`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:64-68`

`fromSsa` always appends functions named `__langc_ineg`, `__langc_sdiv`, and `__langc_srem`. The lexer permits leading underscores (`src/frontend/lexer.cpp:156-162`), and `verify(Program)` rejects duplicate function names.

Evidence:

```text
printf 'fn __langc_sdiv() -> i32 { return 0; }\nfn main() -> i32 { return 0; }\n' \
  | build/debug/langc check /dev/stdin
```

Result: `langc: internal error: SSA duplicate function name`, exit 3. This is a valid accepted source program rejected by the M8 wiring.

**Correction:** Do not inject fake functions; use an internal unique symbol namespace that cannot collide with source names, or represent the intrinsic without a function declaration. Add a source regression using this name.

**Acceptance:** The input above verifies or produces a normal source-language diagnostic, not an internal error; no duplicate function names are generated.

---

## MINOR

### M8-R2-13 — Guard/trap protocol has remaining false accepts and false rejects

**Files:** `src/ssa/typed.cpp:786-790`, `:626-631`, `:751-756`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:50`, `:158-167`, `:180`

- `valid_bool` is only checked to be inside the consuming block; it can be used as an operand to a select, call, or other instruction in that block. Spec 03:158-167 permits it only by the guard branch and debug metadata.
- Unsigned division/remainder accepts `DivisionOverflow` trap metadata at `:626-629`; spec 03:50 reserves that overflow for signed `min / -1`.
- The guard failure must be a `Trap` (`:625-631`); spec 03:167 also permits a verified non-returning runtime trap call.
- Noreturn terminators only require a nonempty callee and no successors (`:751-756`); spec 03:180 requires matching signature, arguments, and hidden sret/environment handling.

**Correction:** Restrict `valid_bool` consumption to the guard terminator/debug uses; reject `DivisionOverflow` for unsigned ops; accept verified noreturn trap calls; validate noreturn call signatures and hidden parameters.

**Acceptance:** A select/call using `valid_bool` is rejected; unsigned division with `DivisionOverflow` is rejected; a valid noreturn trap call verifies; mismatched noreturn signature is rejected.

---

### M8-R2-14 — `M8_IMPLEMENTATION.md` and `TRACEABILITY.md` overstate what the tree proves

**Files:** `reports/m8/M8_IMPLEMENTATION.md:8-22`, `:26-39`, `:40-46`; `reports/m8/TRACEABILITY.md:5-29`
**Spec:** `SCOPE.md §12:506-517`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:64-68`

The documents claim a complete verifier and opcode catalogue, every accepted source function adapted, canonical duplicate edges, and fat descriptor initialization/pairing fixes. The tree contradicts those claims:

- `M8-R2-01` demonstrates a valid source unit call crashes.
- `M8-R2-02` demonstrates cross-component unreachable dominance is accepted.
- `M8-R2-04` demonstrates descriptor pairing/state is not verified.
- `M8-R2-06` demonstrates invalid shapes are accepted.
- `M8-R2-07` demonstrates construction/renaming is absent.
- `M8-R2-11` demonstrates duplicate-edge handling is not canonical.
- `M8-R2-12` demonstrates source-name collision.

`M8_IMPLEMENTATION.md:37-39` admits source rewriting is deferred, and `:34-36` admits descriptor byte-copy is not proven; those are not consistent with the broader completion claims elsewhere in the same report.

**Correction:** Make the reports state exactly which verifier/construction rules are implemented and which remain deferred; remove unsupported claims such as “every accepted source function” and “canonical duplicate edges.” The reports must not be used to waive tests.

**Acceptance:** Report claims map one-to-one to executed tests and code paths, with deferred items explicit and traceable.

---

### M8-R2-15 — BoundsProof/guard bookkeeping accepts noncanonical or duplicate evidence

**File:** `src/ssa/typed.cpp:795-837`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:167`, `:233`

`BoundsProof.id` is only checked with `id < function.proofs.size()`, while `findProof` requires `id == index`. Noncanonical proof IDs can therefore pass the range check but be unusable. Duplicate guards overwrite `valid_block` without rejecting the duplicate. A proof’s carrier is not validated before being matched against `slice.element.addr`.

**Correction:** Require canonical proof index equality, reject duplicate guard value IDs, and validate the proof carrier and producer.

**Acceptance:** Noncanonical proof IDs, duplicate guard values, and proofs with mismatched carriers are rejected.

---

### M8-R2-16 — `destroyPhi` temporary names and duplicate destinations are unsafe

**File:** `src/ssa/typed.cpp:1538`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:326`

Synthetic temporary names use `__ssa_tmpN`, which can collide with user variable names. Duplicate phi destinations are not rejected, so parallel-copy destruction can silently become last-write-wins instead of requiring a swap/parallel-copy sequence.

**Correction:** Use collision-free internal identifiers and reject duplicate destinations or lower them through a parallel-copy algorithm with a temporary.

**Acceptance:** A phi cycle and a user variable named like the temporary verify correctly; duplicate destinations are rejected or correctly copied.

---

### M8-R2-17 — Effect expectations are stricter than the spec for unsafe pointer operations

**File:** `src/ssa/typed.cpp:103-130`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:54`, `:107`, `:131`

`expectedEffects` forces `MayTrap` for `PtrReinterpretUnsafe`, `PtrToIntUnsafe`, `IntToPtrUnsafe`, and `PtrOffsetUnsafe`. Spec 03:54/107/131 requires the unsafe effect but does not make `MayTrap` mandatory for these operations. `testRemainingOpcodeFamilies` sets `MayTrap` and therefore codifies the stricter behavior; a specification-conforming no-MayTrap operation is rejected.

**Correction:** Align the expected effect mask with the normative minimum, or document and test an explicit project decision to require `MayTrap`.

**Acceptance:** A valid unsafe pointer operation without `MayTrap` verifies; any genuinely trapping operation still requires `MayTrap`.

---

### M8-R2-18 — `run_checks.out` is stale and incomplete evidence

**File:** `reports/m8/run_checks.out`, `reports/m8/checks.tsv`
**Spec:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:64-68`

`run_checks.out` has mtime 14:01 and ends at `configure-clang-asan-ubsan`; it does not contain the later build, ctest, format, or test summaries. `checks.tsv` and the logs have mtime 14:32. The check table says 50 PASS, but the command transcript cannot substantiate the later checks.

This is not a product-code failure, and I did not use the stale tail for the verdict; I used `checks.tsv`, `test_counts.tsv`, and the per-configuration logs. Still, the saved evidence is not a reproducible full transcript.

**Correction:** Regenerate the complete `run_checks.out` from the same run that produced `checks.tsv`, or save the per-check command logs that `checks.tsv` references. Do not cite the truncated tail.

**Acceptance:** The transcript covers every PASS row with the matching command and exit code, and its timestamps are consistent with `checks.tsv`.

---

## Verdict rationale

`NEEDS_CHANGES` is required because M8 still has a reproducible valid-source crash (`M8-R2-01`) and a verifier that accepts cross-component unreachable dominance (`M8-R2-02`), plus multiple normative verifier contracts that are either unimplemented or tested against malformed positive fixtures. The source pipeline is wired, and many round-1 fixes are real, but the current tree does not meet the M8 gate in `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:64-68` or the owner amendment requirement for a complete typed-SSA engine/verifier.

The implementer should fix all critical and major findings, replace the malformed positive tests with valid/negative coverage, rerun the affected ASAN/regression checks, and request a fresh reviewer context. M8 remains uncommitted; no M9 work should begin.

No repository files were changed by this review.
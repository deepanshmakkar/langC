I'll start by reading the governing documents and the evidence, then independently verify the diff and rebuild.MILESTONE: M8
VERDICT: OWNER_BLOCKER
CRITICAL: 8  MAJOR: 7  MINOR: 4
FINDINGS: M8-B1; M8-C1–C8; M8-M1–M7; M8-N1–N4
EVIDENCE: `reports/m8/diff.sha256`, `reports/m8/checks.tsv`, `reports/m8/test_counts.tsv`, `reports/m8/run_checks.out`, `reports/m8/logs/`, independent out-of-tree rebuild

The repository is mounted read-only (`findmnt -T .` → `ext4 ro`), so I could not write a new review file under `reports/m8/`. Full result printed below.

---

## M8-B1 — OWNER_BLOCKER — M8 is not authorized and the typed engine is not the source pipeline

**Severity:** Blocker (scope/architecture)
**Spec:** `SCOPE.md:500` — “This amendment does not authorize M8 or any later milestone.” `SCOPE.md:493-494` — source frontend remains scalar. `PROJECT_LEDGER.md:12` — “No M8 started.” `spec/.../08_EXECUTION_PLAN_AND_QUALITY_GATES.md:64-68` — M8 requires SSA construction/destruction and complete verifier.
**Evidence:** `src/driver/main.cpp:203-204` still builds/verifies `langc::ssa::build` and `langc::ssa::verify` (the old scalar SSA). `grep -rn "typed_ssa" src include tests CMakeLists.txt` shows the typed engine is referenced only by `src/ssa/typed.cpp`, its header, the unit test, and `CMakeLists.txt:138`; no driver/frontend caller. `reports/m8/M8_IMPLEMENTATION.md:26-33` itself admits: “not yet the pipeline lowering for all M8 opcodes” and “`renameValues` is analysis metadata, not a full SSA rewrite pass.”
**Correction:** Owner must either (a) approve a written M8 boundary amendment that explicitly authorizes the typed engine and states whether source-pipeline integration is in M8, or (b) defer M8 and remove this staged work from the M8 gate. If (a), wire `typed_ssa` into `src/driver/main.cpp` and produce source-level typed SSA.
**Acceptance:** Signed `SCOPE.md` §12 amendment for M8; driver calls the typed engine; an end-to-end source fixture produces and verifies typed SSA. Until then no reviewer can mark M8 PASS.

---

## CRITICAL findings

### M8-C1 — CRITICAL — Bounds proofs are not tied to the actual `bounds.check`

**File:** `src/ssa/typed.cpp:723-735`, `src/ssa/typed.cpp:738-748`
**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:167` — proof tied to the exact base-provenance token and exact index/length operands; `:233` — reject `element.addr`/`slice.element.addr` without a proof tied to exact base/index/length.
**Evidence:** The proof loop checks that `proof.guard` is `Bounds` and `proof.block` is the success block, and that `proof.index`/`proof.length` are `usize`. It never checks:
- `proof.base_token` equals the `BoundsCheck` instruction’s base token,
- `proof.index` equals the `BoundsCheck` index operand,
- `proof.length` equals the `BoundsCheck` length operand.

The element-address loop only checks `proof->index == inst.operands[1]` and `proof->base_token == inst.base_token` (`:743-744`). A `bounds.check` of length 1 can therefore back an `element.addr` whose proof claims length 100. `proof.length` is not even required to be a defined/dominated value; it is only passed to `type_of`. `tests/unit/ssa_ir_test.cpp:205-233` tests only a changed proof index; there is no base/length mismatch test.
**Correction:** Build a guard→consuming `BoundsCheck` mapping. Require `proof.base_token == check.base_token`, `proof.index == check.operands[0]`, `proof.length == check.operands[1]`; require both component definitions to dominate `proof.block`; require `proof.block` to dominate the element address; reject duplicate proofs for one guard.
**Acceptance:** Negative fixtures for wrong base, wrong index, wrong length, undefined proof component, non-dominating proof; all raise deterministic `runtime_error`; valid bounds fixture passes.

### M8-C2 — CRITICAL — Verifier rejects valid M8 IR

**File:** `src/ssa/typed.cpp:853-857`, `src/ssa/typed.cpp:628-642`, `src/ssa/typed.cpp:654`, `src/ssa/typed.cpp:1220-1223`
**Spec:** `03_...:48` — `ineg.checked` yields `(value, valid_bool)`; `:158` — every value-producing checked op yields both; `:180` — `ret` carries no operand for unit **or aggregate** results; `:141` — unit parameters have no `ValueId`; `:137-138` — `call.indirect` is a normal instruction with a target/signature.
**Evidence:**
- `InegChecked` is grouped with unary one-result ops at `:853-857`, but the checked guard block requires `results.size() >= 2` at `:640`. A valid two-result `ineg.checked` fails the first check; a one-result form fails the second or “checked instruction has no guard.” `ineg.checked` cannot verify.
- `:654` requires `function.result->kind == Unit` when `ret` has no operand, rejecting valid aggregate-returning `ret` (sret).
- `:486-489` and `:514-519` require one `Parameter.value` per signature parameter, so a unit parameter must have a `ValueId`, contrary to `:141`.
- `:1220-1223` treats `CallIndirect` as a named direct call: `require(!inst.callee.empty())` and lookup by name, so every valid indirect call fails. The instruction-level branch at `:1070-1074` only checks result count/type; no function-pointer operand or signature checks exist.
**Correction:** Handle unary checked ops separately from unary wrap ops; permit no-operand `ret` for aggregate results; model unit parameters as erased bindings; implement `call.indirect` operand/signature/sret/environment validation.
**Acceptance:** Positive fixtures for `ineg.checked`, aggregate return, unit parameter, and indirect call; malformed variants rejected.

### M8-C3 — CRITICAL — Verifier has out-of-bounds/UB paths on malformed IR

**File:** `src/ssa/typed.cpp:517`, `src/ssa/typed.cpp:1033`, `src/ssa/typed.cpp:743`
**Spec:** `03_...:221-237` — verifier must deterministically reject malformed IDs/operands, not crash.
**Evidence:** `:517` indexes `function.signature->parameters[parameter.source_index]` with no check that `source_index < parameters.size()`; a malformed `Parameter` causes vector OOB. `:1033` accepts the whole address family with only `!operands.empty()`; `:743` then reads `inst.operands[1]` for `ElementAddr`/`SliceElementAddr`. A one-operand `element.addr` passes the family check and reads past the vector.
**Correction:** Bounds-check `source_index`; require exact operand counts/types for each address opcode before indexing; add ASan/UBSan negative tests.
**Acceptance:** Both malformed cases throw `std::runtime_error` under debug and sanitizer builds, with no crash.

### M8-C4 — CRITICAL — Fat-reference descriptor state and bundle identity are not verified

**File:** `src/ssa/typed.cpp:753`, `:797`, `:799`, `:1088-1151`; `include/langc/ssa/typed_ir.h:234-246`
**Spec:** `03_...:122-128` — descriptor initialization state, region/loan metadata, copy/move mode, join compatibility; `:233` — reject uninitialized/unknown descriptor at `fatref.load`, byte-copy of a live descriptor, incompatible join, carrier/region/mutability mismatch.
**Evidence:** `carrier_data_defined` is filled at `:797` and immediately discarded at `:799`. `FatCarrier::descriptor_initialized` is never read. `FatrefLoad` (`:1100-1105`) only checks one pointer operand, result kind `FatRef`, and carrier existence; it accepts `descriptor_initialized=false`. `tests/unit/ssa_ir_test.cpp:398-424` creates two carriers with `descriptor_initialized=false` and `verify(fn)` passes. `FatrefStore` never updates descriptor state. The paired-phi check (`:771-795`) checks only carrier IDs and edge order; it does not require `carrier.data == data_phi->dest`, `carrier.length == length_phi->dest`, component types, or joined mutability/region/loan compatibility. `FatrefMake` (`:1088-1097`) does not check the result type equals `fat_reference(carrier.element, carrier.mutable_reference)`.
**Correction:** Implement a descriptor-state lattice (initialized/uninitialized/unknown), init on `fatref.store`, require initialized on `fatref.load`, kill on byte writes, merge at CFG joins, and validate carrier/region/loan identity and paired-phi component identity.
**Acceptance:** Reject uninitialized load, byte-copy of live descriptor, incompatible join, mismatched phi components; accept a valid construct/store/load/merge chain.

### M8-C5 — CRITICAL — Large parts of the opcode catalogue are only shape-checked

**File:** `src/ssa/typed.cpp:956-990`, `:969-972`, `:1030-1034`, `:1040-1053`, `:1055-1068`, `:1076-1086`
**Spec:** `03_...:99-141` (per-opcode operand/type contracts), `:230-233` (verifier rejection matrix).
**Evidence:**
- `ptr.to.int.unsafe`/`int.to.ptr.unsafe` (`:969-972`) check only one result and one operand; no pointer/usize types, 64-bit width, or pointee constraints. `tests/unit/ssa_ir_test.cpp:514` passes an `i32` to `int.to.ptr.unsafe`.
- `sext`/`zext`/`trunc` (`:974-979`) only require integer→integer; no width direction. `tests/unit/ssa_ir_test.cpp:517` accepts `sext i32→i32`; `:519` accepts `trunc i32→i32`; `:522-523` accepts same-width `fpext`/`fptrunc`.
- `ref.to.raw` (`:956-960`) only requires pointer→pointer; it cannot distinguish `&T`/`&mut T`/raw pointers, and does not check sized pointee or loan preservation. `ptr.qualify` (`:962-967`) does not enforce `*mut T → *const T` or identical `T`.
- Address family (`:1030-1034`) only requires one result and at least one operand. `tests/unit/ssa_ir_test.cpp:527` passes an `i32` operand to `global.addr`. `field.addr` does not validate `field_index`; `fn.addr` does not record/check callee.
- `load`/`store` (`:1040-1053`) accept aggregate/fat-reference/unit pointees; spec `:132-133` restricts to scalar/thin-reference/function-pointer. No alignment/alias checks.
- `memcpy`/`memmove`/`memset` (`:1055-1068`) only require at least three operands; no dst/src/count types, alignment, overlap, or fat-descriptor protection. `tests/unit/ssa_ir_test.cpp:550-555` accepts pointer/pointer/`u32` and pointer/pointer/pointer operands.
- Aggregate writers/readers (`:1076-1086`) only check result count. `tests/unit/ssa_ir_test.cpp:535-546` accepts `aggregate.make` with one operand, `aggregate.copy` with identical source/destination, `enum.make` without variant ID, and `extractvalue`/`insertvalue` without field indices. `enum.payload` (`:1085-1086`) has no dominating variant-proof check.
**Correction:** Implement per-opcode checks from the spec table; require exact operand counts/types, width/direction, pointee kinds, alignment, aggregate layout/field indices, variant proofs, and overlap/metadata rules.
**Acceptance:** One negative fixture per family (including the above cases); all rejected. Positive matrix per family passes.

### M8-C6 — CRITICAL — SSA construction, dominance frontier, liveness, and critical-edge splitting are incorrect

**File:** `src/ssa/typed.cpp:372-395`, `:404-431`, `:1153-1206`, `:1247-1275`, `:1277-1330`
**Spec:** `03_...:186-191` — duplicate edges canonicalized, phi placement, edge-local copies, critical-edge splitting; `08_...:66` — SSA construction/destruction; `08_...:68` — loops/critical/irreducible CFG tests.
**Evidence:**
- Dominance frontier (`:372-395`) sets `runner` to the first candidate satisfying `dom[runner][candidate] && dom[join][candidate]`. Because entry (0) dominates both, it jumps to entry on the first step instead of walking immediate dominators. It misses intermediate nodes and loop-header frontiers, so `placePhis` misses phis in nested/loop CFGs.
- Liveness (`:404-431`) never adds phi incoming operands to block uses. It also pushes terminator uses unfiltered by block definitions, so values defined in the same block can appear spuriously live-in. `tests/unit/ssa_ir_test.cpp:585-596` only checks a parameter and a dead constant.
- `splitCriticalEdges` (`:1153-1206`) creates a new block and rewrites terminator targets but never adds/updates phi inputs in the target. After a split, target phis have one fewer/more predecessor than their incoming list, so `verify` fails or edge values are wrong. `tests/unit/ssa_ir_test.cpp:449-462` has no phis in the target, so it does not exercise repair.
- `renameValues` (`:1277-1330`) only returns `(block, variable-name)` pairs. It never inserts phis, never consults stacks for uses, never rewrites operands, and never creates new `ValueId`s. `placePhis` (`:1247-1275`) only returns placements. This is not the “SSA construction” required by M8; `M8_IMPLEMENTATION.md:33` admits it.
- `tests/unit/ssa_ir_test.cpp:335-355` uses a `CondBr` whose true and false targets are both block 2, creating a duplicate edge; it only calls `analyzeCfg`, not `verify`.
**Correction:** Use a correct immediate-dominator walk (Cooper–Harvey–Kennedy or Cytron) for DF; add phi incoming operands to liveness uses; split critical edges with phi repair and edge-specific parallel copies; implement full renaming with phi insertion and use rewriting; canonicalize duplicate edges before SSA construction.
**Acceptance:** Nested-loop and irreducible CFG fixtures with expected phi placements; critical edge with phi passes; liveness test where a phi operand is live-in; duplicate-edge CFG verifies after canonicalization.

### M8-C7 — CRITICAL — Unreachable CFG handling violates the synthetic-root rule

**File:** `src/ssa/typed.cpp:326-337`, `:459-469`, `:528-535`
**Spec:** `03_...:189` — for unreachable components, dominator analysis adds a synthetic root edge; no definition in one disconnected component can dominate another.
**Evidence:** Dominators are initialized only for `out.reachable[block]` (`:328-334`); `dominatorsOf` returns empty for unreachable blocks (`:462-464`); `dominates` requires `cfg.reachable[use_block]` (`:535`). Therefore any operand or phi in an unreachable block fails “used outside its dominator,” even when the definition is in the same unreachable component. `tests/unit/ssa_ir_test.cpp` has no unreachable-block verifier test.
**Correction:** Add a synthetic root for unreachable components as specified, or explicitly skip unreachable blocks while still checking their internal consistency; ensure cross-component dominance is rejected.
**Acceptance:** Valid unreachable-component fixture passes; a use crossing disconnected components fails.

### M8-C8 — CRITICAL — Guard protocol is incomplete and unsound

**File:** `src/ssa/typed.cpp:566-600`, `:688-718`, `:150-154`
**Spec:** `03_...:167` — `valid_bool` may be used only by the guard branch and debug metadata; proof tied to the originating opcode; `:145` — signed div/rem `MIN / -1` is a defined invalid case; `:229` — reject invalid checked result/valid pairing.
**Evidence:**
- The guard loop scans instructions in `guard.consuming_block` with `inst.guard == guard.id` (`:586-599`). If there are none, no error. A `bconst`/`icmp` bool can be registered as a `Bounds` guard, consumed by `cond_br`, and used to mint a `BoundsProof` with no `bounds.check` at all.
- The valid-flag use scan (`:688-718`) rejects only instruction operands outside the consuming block. It marks `terminator.value`/`condition` as `uses_value` but does not reject using `valid_bool` as a return value, switch value, or a different branch condition. It also rejects legal debug-metadata uses in other blocks (spec allows debug metadata).
- `guardFor` maps `sdiv.checked`/`srem.checked` only to `DivisionByZero` (`:150-154`). The signed `MIN / -1` case requires `DivisionOverflow` (`03_...:145`); a single guard/trap edge cannot express both trap kinds.
**Correction:** Require each guard’s `valid_value` to be produced by a checked instruction or `bounds.check` in the consuming block; whitelist only the guard branch and debug metadata; add a `DivisionOverflow` path for signed div/rem; validate trap kind against opcode and operands.
**Acceptance:** Guard without producer rejected; `valid_bool` returned/used as another condition rejected; debug use accepted; `sdiv MIN/-1` negative fixture selects `DivisionOverflow`.

---

## MAJOR findings

### M8-M1 — MAJOR — Effect model forbids legal call summaries/NoReturn and mislabels unsafe pointer ops

**File:** `src/ssa/typed.cpp:623`, `:127-134`
**Spec:** `03_...:207` — a call without a summary is `ReadMemory | WriteMemory | MayTrap | UnknownExternal`; a summary may be refined; `call.noreturn.*` adds `NoReturn`. `03_...:195` — raw-pointer precondition violations are UB, not language traps.
**Evidence:** `:623` requires exact equality with `expectedEffects`. `expectedEffects` gives every call the fixed mask at `:132-134` and never returns `NoReturn`; `PtrReinterpretUnsafe`, `PtrToIntUnsafe`, `IntToPtrUnsafe`, `PtrOffsetUnsafe` are forced to `MayTrap` at `:127-131`. A correctly lowered call with a proven summary or `NoReturn`, or an unsafe pointer op without `MayTrap`, is rejected.
**Correction:** Use a required-effect subset/lattice, support verified call summaries and `NoReturn`, and align unsafe pointer effects with the spec.
**Acceptance:** Pure/summary call and `call.noreturn` fixtures verify; unsafe pointer fixtures do not require a trap effect.

### M8-M2 — MAJOR — Duplicate successor edges are rejected instead of canonicalized

**File:** `src/ssa/typed.cpp:490-495`
**Spec:** `03_...:186` — duplicate successor edges are canonicalized before SSA construction.
**Evidence:** The verifier throws `"SSA duplicate successor edge"`; `tests/unit/ssa_ir_test.cpp:338` creates `cond_br(..., 2, 2)` and avoids calling `verify`, so the behavior is untested.
**Correction:** Canonicalize duplicate edges before verification/SSA construction, or preserve stable edge identities with edge-indexed phi inputs as the spec allows.
**Acceptance:** A CFG with duplicate successors verifies after canonicalization; phi inputs are edge-indexed if parallel edges are retained.

### M8-M3 — MAJOR — Type model cannot represent source reference vs raw pointer, region, or loans

**File:** `include/langc/ssa/typed_ir.h:16-42`; `src/ssa/typed.cpp:224-255`
**Spec:** `03_...:29` — fat reference bundle includes kind, mutability, `CarrierId`, `RegionId`; `:104-107` — `&T`/`&mut T`/raw pointer distinctions and loan metadata; `:122-128` — region/loan/descriptor metadata.
**Evidence:** `Type::Pointer` has only `pointee` and `mutable_qualifier`; there is no reference kind, region, loan, or ownership tag. `FatCarrier` has `region`/`loans` but they are never verified. `ref.to.raw` and `ptr.qualify` therefore cannot enforce their source-level contracts.
**Correction:** Add a pointer/reference kind and region/loan identity to the type/carrier model; verify them in the relevant opcodes.
**Acceptance:** `ref.to.raw` rejects unsized and raw inputs; `ptr.qualify` rejects `*const → *mut`; region/loan mismatches at fat-ref joins are rejected.

### M8-M4 — MAJOR — Tests are too weak and some “positive” tests assert invalid IR is accepted

**File:** `tests/unit/ssa_ir_test.cpp:517-559`, `:398-424`, `:308-355`, `:449-462`, `:585-596`
**Spec:** `08_...:68` — every instruction family type/operand/effect tests; fat-ref pair construct/load/store/merge; loops, critical edges, irreducible CFG; verifier catches injected invalid states.
**Evidence:** The suite has 17 functions. `testRemainingOpcodeFamilies` accepts `sext i32→i32` (`:517`), `trunc i32→i32` (`:519`), `global.addr` with an `i32` operand (`:527`), `enum.payload` with no proof (`:549`), `memcpy` with `u32` count (`:550`), and `aggregate.copy` with identical source/destination (`:537`). `testFatReferenceInstructions` accepts `descriptor_initialized=false` (`:420-424`). No positive/negative tests exist for `ineg.checked`, aggregate returns, indirect calls, unreachable CFG, bounds base/length mismatch, aggregate/unit load/store, critical edges with phis, loop phi placement, or `valid_bool` misuse.
**Correction:** Add a per-opcode positive/negative matrix and the missing CFG/fat-ref/guard cases; ensure “positive” fixtures are spec-valid.
**Acceptance:** At least one negative per family and the missing cases above; invalid acceptance tests removed or corrected.

### M8-M5 — MAJOR — Gate evidence is not independently reproducible in the current environment

**File:** `reports/m8/run_checks.sh:49`; `tests/m4/end_to_end_test.sh:10-12`; `reports/m8/logs/ssa-ir-tests.log`
**Spec:** `AGENTS.md` required evidence/commands/exit codes; `08_...:68`.
**Evidence:** I verified the diff hash: `git diff --cached --binary -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/diff.sha256' | sha256sum` → `1eb1f584c04c6da2e492fa9fa65110442f7f5c7958669e68d1e493433d79a95f`, matching `reports/m8/diff.sha256`. I built out-of-tree successfully (`cmake -S ... -B $HOME/m8b -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON; cmake --build` → rc 0) and `langc_ssa_ir_tests` → rc 0. Full `ctest` in that build: 16/19; `langc_m4_e2e`, `langc_m4_differential`, `langc_version_contract` failed with `mktemp: failed to create directory via template ‘/home/debianuser/projects/compiler/.tmp/...’: Read-only file system`, because the scripts hardcode `$root/.tmp`. In-tree `ctest --preset debug` could not write `LastTest.log` due to the read-only mount. `run_checks.sh:49` does `rm -rf build` without checking the exit status; `run()` continues after failure. The new test log only contains the command line, no assertion count.
**Correction:** Make evidence scripts use a writable build/temp root (`TMPDIR` or an out-of-tree build), fail on `rm -rf` errors, record per-test counts, and record the reviewed commit/source hash.
**Acceptance:** `run_checks.sh` completes 79/79 and 9×19/19 in a clean writable checkout, or a documented equivalent; reviewer can rerun with the documented environment.

### M8-M6 — MAJOR — Docs overstate delivered verification and reference a nonexistent spec file

**File:** `reports/m8/M8_IMPLEMENTATION.md:4`, `:8-16`, `:17-21`, `:26-33`
**Spec:** `SCOPE.md:412`; `08_...:64-68`.
**Evidence:** `M8_IMPLEMENTATION.md:4` cites `spec/.../03_SSA_IR.md`, which does not exist; the actual file is `03_IR_AND_OPTIMIZATION_SPEC.md`. `:8-16` claims a “complete M8 opcode catalogue” and “opcode-specific operand/result contracts,” while the code only shape-checks many families. `:17-21` claims coverage of injected-invalid states, but only three invalid cases are tested. `:26-33` honestly admits the pipeline and `renameValues` gaps, but those admissions directly contradict the M8 gate, so the milestone cannot be PASS.
**Correction:** Correct the spec path; restate delivered behavior accurately; do not present the engine as complete until the gate items are implemented.
**Acceptance:** Docs match the tree and the gate; no nonexistent paths; limitations explicitly tied to unmet gate items.

### M8-M7 — MAJOR — Ledger/traceability not updated for this work

**File:** `PROJECT_LEDGER.md:12`, `PROJECT_LEDGER.md:91`
**Spec:** `AGENTS.md` ledger requirements.
**Evidence:** Header says M7 PASS and “No M8 started” (`:12`); the milestone table still says M7 `IN PROGRESS — ... awaiting independent review PASS` (`:91`). No M8 ledger entry exists.
**Correction:** Reconcile the ledger with `32a68b6`/M7 PASS status, and record the M8 scope blocker and decision.
**Acceptance:** Ledger rows and header agree; M8 status reflects OWNER_BLOCKER and no commit.

---

## MINOR findings

### M8-N1 — MINOR — Dead descriptor-tracking code
**File:** `src/ssa/typed.cpp:753`, `:797`, `:799`
`carrier_data_defined` is filled then discarded with `(void)carrier_data_defined`; this signals an incomplete descriptor check. Remove it or implement the intended state check.

### M8-N2 — MINOR — Inconsistent proof ID validation
**File:** `src/ssa/typed.cpp:724`, `:84-89`
`findProof` requires `proof.id == index`, but the proof loop only checks `proof.id < proofs.size()`. A non-canonical proof can pass the loop and then be rejected only if used. Validate `proof.id == index` consistently.

### M8-N3 — MINOR — `destroyPhi` temporary names can collide
**File:** `src/ssa/typed.cpp:1363`
Temporaries are `__ssa_tmpN` strings with no reserved namespace or collision check against source variables. Use a reserved prefix/unique ID and reject collisions.

### M8-N4 — MINOR — Critical-edge splitting reanalyzes the whole CFG per split
**File:** `src/ssa/typed.cpp:1153-1206`
`analyzeCfg` runs inside the outer `while` and the scan restarts after each split; this is O(E²) and can be quadratic on large functions. Compute the split set once, then rewrite edges.

---

## Independent verification summary

| Check | Result |
|---|---|
| Diff identity | PASS — computed pipe hash matches `reports/m8/diff.sha256` (`1eb1f584…a95f`) |
| Evidence timestamps | Consistent: sources 05:36–05:37, in-tree binary 05:46, checks 05:59, diff 06:00. No post-06:00 code change. |
| `checks.tsv` | 79/79 PASS as recorded; `test_counts.tsv` 9 configs × 19/19 |
| Independent out-of-tree build | PASS — `cmake` + full build rc 0 |
| `langc_ssa_ir_tests` | PASS — rc 0 |
| Full out-of-tree `ctest` | 16/19; 3 environmental failures from hardcoded read-only `.tmp` paths |
| In-tree `ctest --preset debug` | Could not write `LastTest.log` (read-only repo) |
| `run_checks.sh` rerun | Not possible unchanged: repo is `ext4 ro`; `rm -rf build` would fail silently |

**Conclusion:** The M8 gate is not met. The typed engine is a standalone library with a partial verifier and incomplete SSA construction, and it is not the source pipeline lowering. More fundamentally, M8 is not authorized by `SCOPE.md` §12 and the ledger still records “No M8 started.” This is an owner scope decision, not an ordinary implementation defect.
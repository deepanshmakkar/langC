I'll start by reading the governing documents and verifying the artifact identity.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 7  MINOR: 3
FINDINGS: R7-01, R7-02 (descriptor); R7-03 (signed div overflow); R7-04 (enum/aggregate); R7-05 (unreachable dominance); R7-06 (guarded unreachable use); R7-07 (construction/renaming); R7-08 (call metadata); R7-09 (tests); R7-10 (effect table); R7-11 (duplicate check); R7-12 (docs/ledger)
EVIDENCE: reports/m8/checks.tsv, test_counts.tsv, run_checks.out, M8_IMPLEMENTATION.md, TRACEABILITY.md, PROJECT_LEDGER.md:12,92; independent rebuild + 38-check probe (14 failures) and mini-probe, logs under $HOME/m8review/logs (repo read-only, not writable by reviewer)

# M8 independent review — round 7

Identity and hygiene verified: `HEAD` = 36e4df34f662; `git diff --cached --binary -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/diff.sha256' | sha256sum` = `d1225ae4dc3822424c7148488593d01d85c8d87e7f1696526194ff87b2cb8d2e`, matching `reports/m8/diff.sha256`; 104 staged files, clean worktree before and after review, no edits made. `reports/m8/M8.diff` itself is excluded via `.git/info/exclude:28` (not part of the staged tree), so the requested exclusion is correct rather than hiding a difference. Repo is mounted read-only; the review built an out-of-tree copy whose `src/ssa/typed.cpp` hash matched the original, so every probe below ran against the reviewed bytes.

Driver wiring is genuine: `src/driver/main.cpp:204-207` builds `ssa::SsaProgram`, runs `ssa::verify`, then `typed_ssa::fromSsa` and `typed_ssa::verify` inside the normal compile path; no disconnected typed path. `langc check` on accepted programs (calls, casts) succeeds. That part of SCOPE §12 is satisfied.

## Findings

### R7-01 CRITICAL — descriptor initialization analysis silently ignores higher-id predecessors
`src/ssa/typed.cpp:963-980` seeds `initialized_carriers` from predecessors only if `carrier_out.find(predecessor) != end()`, and blocks are processed in ascending id order (`carrier_out[block.id]` written at `:1433`). A predecessor with a larger block id (normal for a loop latch or an `else` arm) is skipped, so the intersection is computed over a subset.
Probe: entry 0 → {1,3}; `fatref.store` in 1; join 2 with preds {1,3}; load in 2. Result: **accepted**. The descriptor is uninitialized on the 3 path. Spec 03 §6 requires rejection of "uninitialized/unknown descriptor metadata at fatref.load" and §5 requires compatible descriptor state at joins.
Correction: compute the intersection from the full predecessor set after `analyzeCfg` (or process in reverse-postorder/worklist until a fixpoint); treat unknown predecessors as uninitialized.
Acceptance: the probe above must be rejected; same-slot store→load must still pass; loops with a backedge store must pass.

### R7-02 MAJOR — fatref.load/store do not tie the slot to its carrier, layout, or alignment; live descriptors can be byte-copied
`src/ssa/typed.cpp:1377-1385` (load) checks only `initialized_carriers.contains(inst.operands[0])` (`:1382`) plus carrier existence/type; it never checks that the slot's carrier is the loaded bundle, that the slot is a 16-byte descriptor at 8-byte alignment, or that the bundle metadata matches. `:1386-1398` (store) likewise checks only operand shape and inserts the slot pointer (`:1396`). `Memcpy`/`Memmove` (`:1325-1332`) validate arity/types only.
Probes accepted: load an i32 carrier's slot as a `u8` bundle; `fatref.store` into a `*unit` slot; `memcpy(slot, slot, len)` over a live descriptor followed by load. Spec 03 §3/§5/§6 require 16-byte descriptor typing, 8-byte alignment, matching FatRefValue, and rejection of generic byte-copy of a live descriptor.
Correction: carry slot→carrier identity in the initialized-slot map; require slot pointee to be the descriptor type for the loaded carrier; record alignment; reject/erase state on Memcpy/Memmove/Memset or any unknown write; enforce copy_transfer mode on store.
Acceptance: these three probes rejected; cross-slot and sibling rejects preserved.

### R7-03 CRITICAL — R6-02 is not implemented: signed DivisionOverflow is rejected, and fromSsa emits DivisionByZero for MIN/-1
`src/ssa/typed.cpp:143-157`: `guardFor` returns `DivisionByZero` for all four div/rem ops (`:157`), and the guard-kind check at `:744` requires exact equality, so `SdivChecked` + `DivisionOverflow` is rejected (`SSA checked instruction guard kind mismatch`). `:678-679` rejects only unsigned + DivisionOverflow. In `fromSsa`, `:2050-2052` selects `DivisionByZero` for both signed div/rem unconditionally; `DivisionOverflow` is never emitted.
Probe: MIN/-1 through `fromSsa` produced guard_kind 2 (DivisionByZero), accepted=1; the hand-built signed/DivisionOverflow function was rejected. `FIXES_ROUND_6.md` and `M8_IMPLEMENTATION.md:48` ("division-overflow failure traps") are false. Spec 03 §3.1.1/§3.3 require a distinct DivisionOverflow trap for signed MIN/-1.
Correction: accept `{DivisionByZero, DivisionOverflow}` for signed ops, keep `DivisionByZero` only for unsigned; in `fromSsa`, emit `DivisionOverflow` when both operands are the folded constants INT_MIN/-1 (or at least a distinct guard); keep zero accepted.
Acceptance: signed MIN/-1 accepted with DivisionOverflow; signed zero still accepted with DivisionByZero; unsigned overflow still rejected.

### R7-04 MAJOR — enum and aggregate instructions are unvalidated
`src/ssa/typed.cpp:1352-1365`: `AggregateMake`/`AggregateCopy`/`AggregateMove`/`EnumMake`/`InsertValue` require only `results.empty()`; `ExtractValue`/`EnumTag`/`EnumPayload` require only `results.size() <= 1`. No aggregate pointer operand, field path, layout, overlap/ownership, tag/variant proof, payload type, or unit-payload rule.
Probes accepted: `ExtractValue` with field index 9 on a 2-field aggregate; `AggregateMake` with no fields; `EnumMake` with no operands; `EnumPayload` with no proof (when its effects are declared `None`, see R7-10) and `EnumTag` with no operands (mini-probe). Spec 03 §3/§6 require exact field paths, aggregate layout, and a dominating variant proof for `enum.payload`.
Correction: implement operand/type/layout checks for the aggregate family and a proof token for `EnumPayload` (and `EnumMake`/`EnumTag` tag agreement); reject unit payloads that produce values.
Acceptance: the above probes rejected; valid aggregate/enum constructions still accepted.

### R7-05 MAJOR — unreachable dominance accepts a definition that does not dominate the use
`src/ssa/typed.cpp:607` (inside `dominates`) path-searches successors from the definition to the use block for unreachable uses. Probe: component {1,2,3} with 1→2, 1→3, 2→3; def in 2, use in 3 → accepted, though 1→3 bypasses the def. Spec 03 §4 requires a synthetic root edge per component and ordinary dominance within it; reachability is not dominance. The disjoint-component reject (probe P6.2) still works.
Correction: compute dominators for unreachable components rooted at a synthetic per-component entry (or reject non-dominating defs by intersecting all component entry paths) instead of path search.
Acceptance: bypass probe rejected; independent components still rejected; def-before-use in the same component accepted.

### R7-06 MAJOR — guarded values used in unreachable blocks skip success-edge dominance
`src/ssa/typed.cpp:807-812` skips every unreachable block in the guarded-value scan (`if (!cfg.reachable[block.id]) continue;`). Probe: checked-add guard success 2 / trap 3 inside a disconnected component, result used in the trap block 3 → accepted. Spec 03 §3.3/§6 require the success edge to dominate every guarded use and forbid uses on the failure edge, reachable or not.
Correction: analyze unreachable components (see R7-05) and apply the same guard/proof checks there, or reject guarded values in unreachable components.
Acceptance: the probe rejected; normal guarded use still accepted.

### R7-07 MAJOR — SSA construction and renaming are not the normative algorithm (R6-09 unresolved)
`src/ssa/typed.cpp:1444-1447` takes the last instruction of a definition block as the variable's definition; if it has no results, the definition is silently dropped (`constructSsa` produced no phi, probe P9.1). `:1501-1510` and `:1516-1529` replace every definition value with one phi value in dominated blocks regardless of which definition actually reaches which predecessor; probe P9.2: block1 has `d1=1`, then junk `2`; phi incoming[0]=2 and the use remained `d1`. `renameValues` (`:1745`) returns `(block, name)` pairs with `value = definitions.size()` — metadata only, never mutating `function.values` (probe P9.3). Spec 03 §10 requires dominance-frontier placement **and renaming along the dominator tree**, with the verifier independently checking the result; `renameValues` cannot supply versioned definitions.
Correction: record the actual defining value per definition (not `instructions.back()`), perform stack-based renaming along the dominator tree and rewrite phi inputs per edge; either make `renameValues` produce real definitions or remove it and stop claiming it does.
Acceptance: P9.1/P9.2/P9.3 corrected (phi input is d1, definition not dropped, returned pairs reference real values); `REVIEW_ROUND_5.md` R5-11 cannot recur.

### R7-08 MAJOR — call sret/environment/calling-convention/parameter mapping unchecked (R6-04 partial)
`Program::verify` (`src/ssa/typed.cpp:1638-1675`) checks only arity, arg types, and result type. `sret` and `environment` are never read anywhere in `src/ssa/typed.cpp` (grep: zero matches), and there is no calling-convention or source-to-lowered parameter mapping check. A call with `sret` set to a non-pointer or an arbitrary environment value is accepted once effects/may_trap are consistent. Spec 03 §3.2/§6 require rejection of invalid sret/environment metadata and invalid calling conventions.
Correction: validate `sret` (pointer to the exact aggregate, writable, 8-byte aligned) and `environment` (matching type/region), require sret exactly for aggregate returns, and check the signature's calling convention.
Acceptance: probes with bogus sret/environment rejected; valid direct/indirect calls still accepted.

### R7-09 MAJOR — test suite does not evidence the M8 gate (R6-07 unresolved, admitted)
`tests/unit/ssa_ir_test.cpp`: division guards `:145-162` only DivisionByZero; `destroyPhi` `:358-374` only 2-/3-cycle; fatref `:406-438` same-slot store/load only; `testRemainingOpcodeFamilies` `:477-596` ends by asserting the verifier **throws** (`:584-590`), so most catalogue families have no positive coverage. No `constructSsa`/`renameValues` tests at all; no signed MIN/-1, descriptor join/cross-slot/sibling, memcpy-over-descriptor, noreturn bad signature/args, enum proof, or unreachable-guard tests. The gate (`08_EXECUTION_PLAN_AND_QUALITY_GATES.md:64`) explicitly requires every instruction family type/operand/effect tests plus fatref/bounds/CFG/negative coverage; 19 passing tests do not establish it.
Correction: add the probes above as permanent tests (positive and negative), including full `destroyPhi` permutations and construct/rename behavior.
Acceptance: new tests fail on the current implementation and pass after R7-01..R7-08.

### R7-10 MINOR — effect table omits EnumPayload, causing both false reject and false accept
`src/ssa/typed.cpp:93-140`: `EnumTag` is in the ReadMemory group (`:99`), but `EnumPayload` is absent, so it defaults to `None` (`:139-140`). A producer declaring the semantically correct `ReadMemory` is rejected (`SSA instruction effect declaration mismatch for opcode 69`), while one declaring `None` is accepted with no proof. Spec 03 §5 lists enum payload extraction as reading memory.
Correction: add `EnumPayload` (and audit `StringLiteral`/`SliceFromArray`) to the effect table with §5 effects.
Acceptance: EnumPayload with ReadMemory accepted; still rejected without proof (R7-04).

### R7-11 MINOR — duplicated result check for PtrEq/PtrNe
`src/ssa/typed.cpp:1159-1160` calls the identical `require_result(0, *inst.type);` twice; the second is dead.
Correction: delete one line.

### R7-12 MINOR — documentation/ledger/evidence claims still inaccurate
`reports/m8/M8_IMPLEMENTATION.md:39` claims "`renameValues` supplies versioned analysis definitions" (false, R7-07); `:48` claims "division-overflow failure traps" (false, R7-03); `PROJECT_LEDGER.md:92` cites `reports/m8/REVIEW_ROUND_6.md`, which does not exist in `reports/m8/` (only `FIXES_ROUND_6.md`); the round-6 review result was never saved as AGENTS.md step 4 requires, and the ledger still says M8 "in progress" (`:12`). Gate evidence itself (`checks.tsv` 78 PASS rows, `test_counts.tsv` 19/19 × 9 configs, `run_checks.out` "M8 checks: 0 failure(s)") is internally consistent but was produced before the gaps above were probed; `run_checks.sh` writes `$ROOT/.tmp` and `build`, so it cannot be rerun on the read-only checkout.

## R6 item status (independent verification)

| Item | Status | Note |
|---|---|---|
| R6-01 result types | FIXED | constants/Bool/Icmp/Fcmp/Char/Ptr all rejected on mismatch (probes P1.4–P1.7); duplicate line R7-11 |
| R6-02 signed DivisionOverflow | NOT FIXED | R7-03: signed/DivisionOverflow rejected; MIN/-1 emits DivisionByZero |
| R6-03 descriptor exact slot | PARTIAL | cross-slot/sibling/wrong-slot reject, but join is unsound (R7-01) and slot metadata unchecked (R7-02) |
| R6-04 noreturn | FIXED (direct/indirect/Never/args) | sret/env remain unchecked (R7-08) |
| R6-05 FieldAddr / EnumPayload | PARTIAL | FieldAddr exact field passes; enum proof absent (R7-04) |
| R6-06 same-component unreachable | PARTIAL | disjoint components rejected, but path-reachability ≠ dominance (R7-05) |
| R6-07 tests | NOT FIXED | R7-09 |
| R6-08 docs | NOT FIXED | R7-12 |
| R6-09 construction/renaming | NOT FIXED | R7-07 |
| R6-10 guarded unreachable use | NOT FIXED | R7-06 |
| R6-11 cycle termination | FIXED | all 3/4/5-cycle permutations terminate with 0 mismatches |

No OWNER_BLOCKER: every finding above is an ordinary in-scope defect against the normative spec/gate; none needs an owner decision.

Skipped: full 9-configuration rerun and clang-tidy/format re-execution (repo read-only; prebuilt debug/asan test binaries pass); no LLVM/e2e differential rerun. Risk: the probe binary was hand-built against `typed.cpp`, so a defect could in principle be probe-side — each failing probe was cross-checked against the cited source line, and P5.4 was re-run to separate effect-table noise from the payload check.

Status: M8 review complete — NEEDS_CHANGES (2 critical / 7 major / 3 minor); report above is the full review, to be saved by the implementer as `reports/m8/REVIEW_ROUND_7.md`.
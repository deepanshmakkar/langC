I'll start by verifying the review baseline: the frozen diff hash, the tree state, and the evidence documents.## Verdict

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 6
FINDINGS: F1 src/ssa/ssa.cpp:542,576-585; F2 src/ssa/ssa.cpp:330-345;
          F3 reports/m10b/M10B_IMPLEMENTATION.md:28,31-41;
          F4 reports/m10b/M10B_IMPLEMENTATION.md:84, research/DECISION_LOG.md:104,
             reports/m10b/mutations.log:6,16,30, reports/m10b/mutations.sh:68;
          F5 src/ssa/opt.cpp:99-103,2508-2516 + reports/m10b/M10B_IMPLEMENTATION.md:57;
          F6 tests/unit/ssa_opt_test.cpp:2046-2052
EVIDENCE: reports/m10b/M10B.diff (sha256 c7fd389e…145914e),
          reports/m10b/checks.tsv, test_counts.tsv, mutations.log,
          byte_equality.tsv, pipeline-O1.txt, pipeline-O2.txt
```

The reviewed change is exactly `git diff HEAD` staged against `578c1ae` (parent `476198c`), frozen as `reports/m10b/M10B.diff`. The recorded digest is a bare hash rather than a `sha256sum -c` line; the computed SHA-256 equals it exactly. Applying the gate's exclusion list and comparing with `cmp` gives rc 0. `spec/` and `SCOPE.md` are unmodified. The `AGENTS.md` diff is the Pi→OpenCode reviewer-harness migration; it does not weaken a milestone gate. No M11, no source syntax, no change to `578c1ae`.

## Findings

| ID | Severity | Location | Spec / contract | Finding | Correction / acceptance |
|---|---|---|---|---|---|
| F1 | MINOR | `src/ssa/ssa.cpp:542`, `:576-585` | `reports/m10b/PROPOSAL.md:109` (V2: “exactly one alloca per slot”); `spec/.../03_IR_AND_OPTIMIZATION_SPEC.md:193-217` | The verifier rejects a duplicate alloca but never rejects a slot with **no** alloca. `slot_allocated` is only set and tested for duplicates; there is no post-loop completeness check. A verified function may therefore contain a slot with zero allocas, contrary to approved V2 and to `M10B_IMPLEMENTATION.md:33` (“one alloca per slot”). | Add after the alloca loop: `for (i) if (!slot_allocated[i]) throw std::runtime_error("SSA slot has no alloca");`; add a `testVerifierMemoryRules` negative (slot declared, no access). Acceptance: the probe below is rejected with a named diagnostic, the new test asserts it, and the gate stays green. |
| F2 | MINOR | `src/ssa/ssa.cpp:330-345` | `reports/m10b/PROPOSAL.md:70` (`SsaFunctionEffects.function` range/unique checked); V1 “classes/effects in range” | `program.call_effects` is never validated globally. `effectsFor` scans entries matching the called function's index; out-of-range entries and duplicate entries for functions that are never called are silently ignored. The per-call duplicate/missing checks work, so there is no current miscompile, but the verifier is weaker than the approved metadata contract. | Validate `call_effects` before instruction checks: `entry.function < functions.size()`, and each `entry.function` occurs once, with diagnostics; add negatives for out-of-range and duplicate-uncalled entries. Acceptance: probe rejected; tests assert both diagnostics. |
| F3 | MINOR | `reports/m10b/M10B_IMPLEMENTATION.md:28`, `:31-41` | `reports/m10b/PROPOSAL.md:108-118` | The document claims “Numbering follows PROPOSAL (one-to-one)” but lists V1 twice (`:28`, `:31`) and then shifts V2–V11. Its V10 says “covered by V2”, and its V11 is “effect table completeness for calls”, whereas the proposal's V11 is exact-field access. This breaks the V1–V11 traceability the milestone is accepted against. | Give one row per proposal V1–V11, or a mapping table with the exact proposal number, and state combined checks explicitly. Acceptance: every implementation row maps 1:1 to a proposal rule; no duplicate V number. |
| F4 | MINOR | `reports/m10b/M10B_IMPLEMENTATION.md:84`; `research/DECISION_LOG.md:104`; `reports/m10b/mutations.log:6,16,30`; `reports/m10b/mutations.sh:68` | `AGENTS.md:19-25` (commands, exit codes and counts as evidence); `spec/.../08_EXECUTION_PLAN_AND_QUALITY_GATES.md:3` | The documents say every mutant log entry “names the failing assertion”, but 3 of 44 killed lines say `no diagnostic captured`: `no-load-licm`, `no-store-root`, `dce-erases-alloca`. The kills are real (`rc=134`, build rc 0), but the harness only greps `Assertion|FAILED|terminate called|what()` and misses the randomized test's `fprintf`/`abort` messages. | Capture `abort|memory iteration|missing diagnostic|SSA ` in the reason grep (or log the first stderr lines), rerun the harness, or qualify the claim. Acceptance: `grep -c "no diagnostic captured"` is 0, or the docs explicitly state the 3 exceptions. |
| F5 | MINOR (latent) | `src/ssa/opt.cpp:99-103` (contract), `:2508-2516` (code); `reports/m10b/M10B_IMPLEMENTATION.md:57` | `spec/.../03_IR_AND_OPTIMIZATION_SPEC.md:286` (store elimination needs alias/effect proof), `:211-215` (alias rules) | The deleted DSE load barrier **is** unreachable in the fixed O2 pipeline: `store-forward` runs immediately before DSE, removes every same-block load that reads the exact access, and any load separated by a call/alias writer is protected by the retained writer barrier. Deleting it loses no optimisation there. But the contract still says the precondition is “no intervening may-alias read or write”, and the argument says “no intervening aliasing load or call”; DSE itself no longer checks the read. Fed a verifier-admitted `store; load; store` directly, DSE would erase the store while the load survives. DSE is currently private (`anonymous namespace`, only called from `optimize`), so this is latent, not a source-program miscompile. | Either restore the load barrier (cheap; the scan is already O(n²)) or make the contract precondition explicitly “store-forward has run immediately before on the same function/block”, add a debug assertion/test for that stage order, and update `M10B_IMPLEMENTATION.md:57`. Acceptance: contract text matches code; a direct-DSE test preserves the load or direct invocation is impossible by construction. |
| F6 | MINOR | `tests/unit/ssa_opt_test.cpp:2046-2052` | `spec/.../03_IR_AND_OPTIMIZATION_SPEC.md:316` (LICM load proof); `AGENTS.md:19` (evidence honesty) | The comment says SROA/promote/store-forward/load-CSE/DSE are “asserted to fire”, but the test only accumulates `slot_drops/load_drops/store_drops` and asserts each is non-zero across 200 seeds; the following sentence itself admits disabling SROA/SF/LCSE/DSE individually does not change the verdict. Only aggregate coverage is asserted, not per-pass firing. | Change “asserted to fire” to “exercised”, or track per-pass `changed` counts and assert each. Acceptance: the comment matches the assertions; no claim of per-pass assertion remains. |

## What I verified as sound (no finding)

- **Promotion dominance direction**: `src/ssa/opt.cpp:2678-2684` correctly uses `dom[load.block][store.block]` for `dominators()` indexed `[block][dominator]`; same-block uses `store.index < load.index`; aggregate slots are skipped (`:2669-2672`), and single-store/at-least-one-load guards are present.
- **Address-class closure and binding**: `src/ssa/ssa.cpp:581-585` forces Address ⇔ alloca result; access validation (`:588-640`) requires the address to be the alloca destination, the slot to match, power-of-two width, bounds via subtraction, scalar whole-slot or exact aggregate field, and load/store typing.
- **Effect equality**: per-instruction `effects == effectsFor(...)` including calls; call declarations are required. The only gaps are the global `call_effects` checks in F2.
- **Call/writer barriers**: `storeForward`/`loadCse` stop on `memoryWriter(prior) && aliasOf(...) != NoAlias`; `loadLicm` treats every call as a sentinel and every store to the load's address as a block. The merged `memoryWriter(prior) && aliasOf(...)` condition is behaviour-preserving for every verified kind: every `Call` is `WriteMemory|UnknownExternal` and `aliasOf(Call, access)` is `MayAlias`; the only non-call writer is `Store`; non-access non-writers remain `false`; non-accesses get `MayAlias`. The old `prior.kind == Call ||` disjunct was redundant.
- **SROA**: field split, exact-field rewriting, old alloca removal and slot remap are consistent; unused fields keep a dead alloca and zero-init, as documented.
- **Typed and LLVM projection**: `FieldAddr` is emitted only for exact aggregate fields, addresses/types are set explicitly, and `slotType`/`slotField` agree with canonical offsets. LLVM struct literals match the canonical I32/Bool layouts (including `{i1,i32}` and `{i32,i1}`). Every alloca gets a `zeroinitializer` store.
- **DSE in-pipeline**: after store-forward, an intervening same-field load is always forwarded; a disjoint field is `NoAlias` and does not observe the store; a call or aliasing write stops DSE. No optimisation is lost by not checking loads in the current pipeline (see F5 for the standalone contract gap).
- **Round-10 fixtures/mutants**: the four new fixtures fail when their guards are deleted, at the expected assertions:
  - `testLoadCseRespectsCall` `tests/unit/ssa_opt_test.cpp:2975` — `load-cse-call-barrier`;
  - `testDeadStoreRespectsCall` `:2909` — `dse-call-barrier`;
  - `testLoadLicmRespectsStore` `:3011` — `load-licm-store-barrier`;
  - `testLoadLicmRespectsCall` `:3050` — `load-licm-call-sentinel`.
  The five new mutants are killed by those specific fixtures, not incidentally; `store-forward-barrier` dies at `testStoreForwardSameBlock:2857`. All 44 mutants reran as `killed rc=134`, 0 survived.
- **Gate counts**: `checks.tsv` has 102 data rows and 102 matching logs, all PASS; `test_counts.tsv` has 9 configurations × 21 ctest tests and the ctest logs contain both `langc_ssa_opt_tests` and `langc_llvm_memory_tests`; `byte_equality.tsv` has 48/48 `yes` rows; O1 has 9 stages and O2 has 24, reproduced exactly from fresh dumps; `grep -c killed` is 44.
- **Scope**: no `spec/` or `SCOPE.md` diff; no source-syntax/parser/sema changes; no M11 files; the only non-M10b document change is the reviewer-harness migration in `AGENTS.md`.

## Checks run (exit codes)

| Check | Result |
|---|---|
| SHA-256 of `reports/m10b/M10B.diff` vs `M10B.diff.sha256` | equal: `c7fd389e3667c9111b4dbd1e08161af9637675b710db63be7bcadd23e145914e` |
| Gate's `git diff HEAD` exclusion list `\| cmp - M10B.diff` | rc 0 |
| `git diff HEAD -- spec SCOPE.md` | 0 lines, rc 0 |
| Scratch debug configure + build (`/dev/shm` copy) | rc 0 |
| `langc_ssa_opt_tests` (scratch debug) | rc 0 |
| `langc_llvm_memory_tests` (scratch debug) | rc 0 |
| `ctest --preset debug -j4` | rc 0, 21/21 passed |
| O1 stage dump vs `pipeline-O1.txt` | rc 0, 9 stages exact |
| O2 stage dump vs `pipeline-O2.txt` | rc 0, 24 stages exact |
| `bash reports/m10b/mutations.sh` in scratch | rc 0; 44 killed, 0 survived; log identical modulo path prefix |
| Prebuilt repo `build/{asan,ubsan,asan-ubsan,release}/langc_ssa_opt_tests` | all rc 0 |
| Prebuilt `build/asan/langc_llvm_memory_tests` | rc 0 |
| Verifier probe: slot with no alloca + duplicate/out-of-range `call_effects` | compile/run rc 0; output `ACCEPTED: no alloca for slot 0 + duplicate/out-of-range call_effects` (F1/F2) |
| Verifier probe: zero-size/Unit scalar slot | rc 0; output `REJECTED: SSA scalar slot element has no width` (V7 is covered indirectly) |
| Evidence row/log counts | 102 rows/102 logs; 9×21; 48/48 `yes`; 44 killed, 3 `no diagnostic captured`; O1 9 / O2 24 |

The full 102-row `run_checks.sh` gate was **not** re-executed end-to-end (it rebuilds nine configurations plus the baseline worktree), and the 48/48 byte-equality run was not independently rebuilt; I inspected `byte_equality.sh`, all 48 TSV rows, and the gate logs, and reran the highest-risk components above. The 3 `no diagnostic captured` kills are genuine `rc=134` kills, not survivors.

No repository files were modified; all builds, mutants and probes ran from `/dev/shm` copies or the prebuilt binaries.

Skipped: full gate and independent byte-equality rebuild. Risk if F1/F2/F5 are waived: the verifier remains weaker than the approved V1–V11 and DSE's contract has a latent standalone-order dependency, though no source program can allocate slots yet.
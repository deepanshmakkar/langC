I'll start by reading the review request and the fix reports.Review saved to `/home/debianuser/m10b-review-10.md` (the repo itself was not touched; all experiments ran in throwaway copies under `$HOME/rs`).

## What I re-verified first
- Diff identity: `sha256sum reports/m10b/M10B.diff` = `b0b1d103…e176`, matches `reports/m10b/M10B.diff.sha256`; `git diff HEAD` minus the gate's `diff-matches-tree` exclusions `cmp`s clean against it (rc=0). HEAD = `578c1ae2e359ecea3e21d21ee2c994c72f43ad3c`. `git diff HEAD -- spec/` empty; no M11 in `src/`/`include/`; `research/DECISION_LOG.md` only *appends* D08/D09, D01–D07 intact.
- Evidence tables: `checks.tsv` 102/102 PASS with exactly 102 logs and no orphan log/row; `test_counts.tsv` 9×21 all "100% tests passed"; `mutations.log` 39 killed / 0 survived; `byte_equality.tsv` 48/48 `yes`.
- Byte-equality control reproduced independently: extracted `578c1ae` (`git archive`) and the working tree (`git ls-files | tar`) into scratch, built both Release, compiled all 16 workloads at O0/O1/O2 — 48/48 baseline and 48/48 ours hashes equal the recorded values. Genuine.
- O2 = 24 stages (`src/ssa/opt.cpp:2824-2851`) equals `reports/m10b/pipeline-O2.txt` and the *executed* `--dump-passes` list (row `opt-dump-contract-o2` diffs the dump against that file); `PROPOSAL.md:193-199` says 24. Round-9 R9-1 is resolved.
- Round-9 load-licm claim is true: with `loadLicm` returning early, the randomized test aborts with `memory iteration 0: loop load not hoisted`.
- Scratch `ctest` 21/21; the six `disable_pass` mutants are killed by *fixture* tests (I reproduced each).

## Findings

**M1 — MAJOR — `loadCse`'s writer barrier is untested and two docs say it is "fixture-only".**
- Code: `src/ssa/opt.cpp:2481-2483` (`if (memoryWriter(prior) && (prior.kind == Call || aliasOf(prior, load) != Alias::NoAlias)) break;`).
- False claims: `tests/unit/ssa_opt_test.cpp:2048-2049` and `reports/m10b/M10B_IMPLEMENTATION.md:77` ("the memory-writing-call barrier of store-forward/load-CSE/DSE/load-licm are fixture-only").
- Rule: spec `03 §9.1` — merging memory reads must respect calls and aliasing stores (call = Read+Write, `03:206-207`, cited by `PROPOSAL.md:180`); AGENTS.md requires evidence that fails when a guard is removed.
- Evidence: no test has `load; call; load` or `load; store; load` under the O2 pipeline (only `testStoreForwardSameBlock:2846-2849` covers the store-forward barrier). Deleting the `break` and rebuilding the suite → **rc=0**. A regression here merges loads across a call/store and miscompiles silently; nothing in the gate would catch it (corpus has no slots).
- Correction: two O2 fixtures (`load S; call f; load S` → 2 loads; `load S; store S; load S` → 2 loads) plus two `run_mutant` entries; fix both doc sentences.
- Acceptance: deleting the barrier fails `langc_ssa_opt_tests`; the labels appear in `mutation-labels.txt`/`mutations.log`.

**M2 — MAJOR — `loadLicm`'s store and call barriers are untested.**
- Code: `src/ssa/opt.cpp:2762-2767` (call sentinel + in-loop store addresses) and `:2783` (skip).
- Coverage: the only load-licm test (`tests/unit/ssa_opt_test.cpp:2937-2975`) has no store and no call in the loop; the randomized loop seed stores a *different* slot and emits no calls.
- Evidence: deleting `written.push_back(kNoValue)` → suite **rc=0**; deleting the `Store` arm → suite **rc=0**. Hoisting a load across `store S; load S` or a call is a miscompile no gate would see.
- Correction: two loop fixtures (same-slot store in loop; memory-writing call in loop) asserting no hoist, plus two mutants.
- Acceptance: deleting either barrier fails the suite.

**m1 — MINOR — `deadStoreElimination`'s load barrier is dead at O2 and unpinned.**
- `src/ssa/opt.cpp:2511-2513`. `storeForward` runs first and always forwards `store S(off,w); load S(off,w)` in one block, so the guard cannot fire; deleting it → suite **rc=0** (surviving mutant), while `PROPOSAL.md:244` promises "one mutant per guard".
- Correction: delete it (or pin it directly and justify), so the sentence and the code agree.

**m2 — MINOR — PROPOSAL overstates the randomized test's discrimination.**
- `reports/m10b/PROPOSAL.md:252-255` claims the slot/load/store counters show "SROA/promote/store-forward/load-CSE/DSE firing". Isolated run of that test only (`main` patched, `[[maybe_unused]]` on the other tests): baseline rc=0; `sroa` off → rc=0; `storeForward` off → rc=0; `loadCse` off → rc=0; `deadStoreElimination` off → rc=0; `slotPromote` off → rc=134 `memory seeds: slots 0 loads 200 stores 200 transformed`; `loadLicm` off → rc=134. Only slot-promote (slot_drops — sroa only *grows* the slot count) and load-licm are discriminated.
- Correction: reword to "counters detect slot-promotion and load-licm; the other four are pinned by fixtures + `disable_pass` mutants" (or add per-pass counters).

Note (no ID): repo `build/release/langc` (14:13) is older than four modified sources, yet a fresh Release build reproduces every recorded `ours_sha`, so the evidence stands — but the gate should rebuild release before the byte-equality row.

Not checked: no execution-level probe of the memory passes beyond the existing differential fixture (no source language can allocate slots); I relied on code reading plus mutants for the typed projection and LLVM emission. Risk: a miscompile in an untested barrier shape (exactly M1/M2) would ship unnoticed.

MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 2  MINOR: 2
FINDINGS: M1 src/ssa/opt.cpp:2481-2483 (+tests/unit/ssa_opt_test.cpp:2048-2049, reports/m10b/M10B_IMPLEMENTATION.md:77); M2 src/ssa/opt.cpp:2762-2767,2783; m1 src/ssa/opt.cpp:2511-2513; m2 reports/m10b/PROPOSAL.md:252-255
EVIDENCE: sha256+cmp of reports/m10b/M10B.diff; fresh 578c1ae + worktree Release builds (48/48+48/48 hashes = byte_equality.tsv); isolated testRandomizedMemoryInvariants with each pass disabled; full-suite runs with 4 barrier mutants; scratch ctest 21/21; checks/test_counts/mutations/byte_equality recount; --dump-passes vs pipeline-O2.txt
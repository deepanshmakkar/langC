# M10b code review request (round 18)

Prior rounds: `REVIEW_CODE_ROUND_1..6.md` with fixes `FIXES_CODE_ROUND_1..6.md`; round 7's verdict
file was not persisted (artifact loss, recorded in `FIXES_CODE_ROUND_7.md`), whose findings table is
the current source of what round 7 reported; round 8's verdict was `NEEDS_CHANGES` (0/1/5) and its
fixes are in `FIXES_CODE_ROUND_8.md` (randomized memory-IR coverage, the `AGENTS.md` merge artifacts,
three contract texts, and the inert `alias` stage, now deleted — O2 is 24 stages and the memory
passes call `aliasOf` directly). Round 9's verdict was `NEEDS_CHANGES` (0/0/3) and its fixes are in
`FIXES_CODE_ROUND_9.md` (the O2 stage count in `PROPOSAL.md`, the randomized generator now carrying
a canonical loop whose invariant load must be hoisted plus a fire-assertion, and the bogus
"no alloca has zero uses" promise replaced by the slot-id invariant the test asserts). Round 10's
verdict was `NEEDS_CHANGES` (0/2/2) and its fixes are in `FIXES_CODE_ROUND_10.md`: four memory-writer
barriers now have fixture pairs and mutants, the redundant `prior.kind == Call ||` disjunct was
merged into one `aliasOf` condition, DSE's unreachable load barrier was deleted, and the randomized
test's detection limit is stated where it was previously overstated. Round 11's verdict was
`NEEDS_CHANGES` (0/0/6), all fixed and recorded in `FIXES_CODE_ROUND_11.md`: a slot without an
alloca and an invalid `call_effects` table are now rejected (with mutants), the DSE contract states
the store-forward stage-order precondition it relies on, the V-table is one-to-one again, and the
mutation log now captures every diagnostic form. Round 12's verdict was `NEEDS_CHANGES` (0/0/7),
all documentation or fixture accuracy defects fixed in `FIXES_CODE_ROUND_12.md`: the V-table is now
one row per proposal rule with the real diagnostics, the uncalled-function duplicate fixture really
is uncalled, the DSE stage order names `load-cse` as the stage in between, and three stale counts,
the rule references and the randomized-test wording were corrected. Round 13's verdict was
`NEEDS_CHANGES` (0/0/2), both documentation residuals fixed in `FIXES_CODE_ROUND_13.md`: every
backticked diagnostic in `M10B_IMPLEMENTATION.md` §2 now exists literally in `src/ssa/ssa.cpp`, V6
and V11 no longer duplicate each other, and `RESEARCH_RECORD.md` cites V5/V6/V11. Round 14's verdict
was `NEEDS_CHANGES` (0/0/3), all documentation or comment accuracy: stale references to a test name
renamed in round 6, an unsupported executable-size claim, and a comment calling a store-only slot's
write observable. Round 15's verdict was `NEEDS_CHANGES` (0/0/2), both documentation: the alias rows now
match `PROPOSAL.md` §5.1 and `src/ssa/opt.cpp` case for case (disjoint ranges of one slot are
`NoAlias`), and the last unresolvable backticked test name is gone. Round 16's verdict was
`NEEDS_CHANGES` (0/0/2): the `alias default` mutant the proposal promised now exists by that name
(`alias-default`, killed at `tests/unit/ssa_opt_test.cpp:2808`), giving 47 mutants, and the alias
decision rule plus the `m10b.alias.1` contract string now state the disjoint-range case. See
`FIXES_CODE_ROUND_16.md`. Round 17's verdict was `NEEDS_CHANGES` (0/0/1): the mutant breakdown
double-counted the inline slot-refusal mutant as its own category — the categories now sum to 47
(6 `disable_pass` + 17 `disable_check` + 24 `run_mutant`), see `FIXES_CODE_ROUND_17.md`. Mutant
count is 47. Verify every claim against the diff yourself.

Reviewer: fresh context, read-only. Do not modify the repository; save your verdict file yourself and
report the path.

## What to review

- Milestone: **M10b** — memory substrate (slots, aggregates, `Alloca`/`Load`/`Store`, value classes,
  effect declarations) and the six transformations, on top of M10a.
- Base commit: `578c1ae` (M10a accepted). The reviewed change is `git diff HEAD` at the time of
  dispatch, frozen as `reports/m10b/M10B.diff`; its SHA-256 is in `reports/m10b/M10B.diff.sha256`.
  The diff is git-ignored (`.git/info/exclude`) so verify the hash and `git diff HEAD` yourself.
- Approved design: `reports/m10b/PROPOSAL.md` revision 10. Owner decisions (all approved):
  IR amendment with V1–V11; IR-level evidence accepted where the source language cannot express the
  construct; substrate plus all six transformations with conservative alias analysis; ADCE keeps the
  M10a control-dependence implementation as an implementation-level deviation.

## Files of interest

- `include/langc/ssa/ssa.h` — IR delta (`SsaSlot`, `SsaAggregate`, `SsaField`, `SsaValueClass`,
  `SsaEffect`, `SsaFunctionEffects`, new instruction kinds/fields, factories).
- `src/ssa/ssa.cpp` — V1–V11 verifier rules, `effectsFor`, `newValue`, `call_effects` population.
- `src/ssa/opt.h` / `src/ssa/opt.cpp` — `Alias`/`aliasOf`, `sroa`, `slotPromote`, `storeForward`,
  `loadCse`, `deadStoreElimination`, `loadLicm`, `compactValues`, DCE store roots, GVN memory skip,
  inlining refusal, contract table, O1/O2 pipelines.
- `src/ssa/typed.cpp` — projection of memory IR into the M8 typed model.
- `src/llvm/llvm_ir.cpp` — slot/aggregate emission.
- `tests/unit/ssa_opt_test.cpp` — every declared test incl. V1–V11 negatives (with the six V2/V9
  acceptance fixtures), six transformation fixtures, `testStoreIsDceRoot`,
  `testInlineRefusesSlotCallee`, `testGvnDoesNotMergeMemory`.
- `tests/unit/llvm_memory_test.cpp` — emits the memory fixture at O0/O1/O2 (`argv[2]`) and returns 9
  only because an unwritten slot is zero-initialized.

## Evidence to check, not to trust

- `reports/m10b/M10B_IMPLEMENTATION.md` (design + tables), `reports/m10b/RESEARCH_RECORD.md`
  (per-pass motivation, pre/postconditions, alternatives, failures), `reports/m10b/TRACEABILITY.md`.
- Gate: `reports/m10b/checks.tsv` (102 checks, 0 FAIL, one log per row under `reports/m10b/logs/`),
  counts in `reports/m10b/test_counts.tsv` (9 configurations × 21 ctest tests); O1 dump pinned at 9
  stages and O2 at 24 by ordered fixtures `reports/m10b/pipeline-O1.txt`/`pipeline-O2.txt`; row
  `m10b-memory-differential` links the memory fixture at O0/O1/O2 against
  `reports/m10b/mem_wrapper.c`, runs all three and requires stdout `9`.
- Mutants: `reports/m10b/mutations.sh` (47 labels), fixed label list
  `reports/m10b/mutation-labels.txt`, log `reports/m10b/mutations.log`; every mutant must be killed
  and the label set must match exactly.
- `reports/m10b/byte_equality.sh`/`byte_equality.tsv`: 48/48 per-level IR hashes equal to `578c1ae`,
  with compiler exit statuses checked and hash lengths validated.
- Byte equality: `reports/m10b/byte_equality.tsv` — 48 rows (16 workloads × O0/O1/O2) `equal=yes`
  against the `578c1ae` worktree in `build/m10b/base`.
- Measurements: `reports/m10b/opt_vs_baseline_578c1ae.tsv` vs `reports/m10b/baseline_578c1ae.tsv`.
- Decisions: `research/DECISION_LOG.md` D08/D09 (D01–D07 must stay intact).

## Focus areas

1. **Verifier soundness.** Can any verified program violate the memory model? Check V1–V11 for holes:
   effect equality, aggregate canonical layout, slot shape, alloca placement/uniqueness, address
   class closure, access bounds/field exactness, typing, use positions. Try to build IR that passes
   `verify` but makes a pass emit invalid IR or change observable behaviour.
2. **Pass soundness.** For each pass: does the precondition really hold where it is applied? Are
   effects/traps preserved? Does `compactValues` keep addresses bound to their alloca? Does DCE keep
   stores and epilogue effects? Does `loadLicm` respect calls and aliasing stores, including nested
   loops? Does inlining truly refuse every slot-bearing callee (including transitive cases)?
3. **Interaction with M8/M10a.** Does the typed projection re-verify memory IR through the M8
   provenance/extent model? Is O1's 9-stage and O2's 24-stage pipeline exactly as specified? Is GVN
   excluded from memory operations? Does the O1 addition (slot promotion) preserve M9/M10a behaviour
   on the existing corpus?
4. **Evidence honesty.** Are the mutation claims real (mutate a check yourself and confirm the suite
   fails)? Is the byte-equality control genuine? Are runtime claims absent/labelled correctly? Do the
   docs match the code (messages, counts, stage names)?
5. **Scope.** No normative spec edits, no source-language features, no M11 work, `578c1ae` preserved.

## Required output

Write your review to a file you choose and report the path, then summarize in this shape:

```text
MILESTONE: M10b
VERDICT: PASS | NEEDS_CHANGES | OWNER_BLOCKER
CRITICAL: <n>  MAJOR: <n>  MINOR: <n>
FINDINGS: <IDs + file:line, or NONE>
EVIDENCE: <paths/commands you ran>
```

Each finding must state severity, file:line, the rule or spec reference, a reproducing command or
fixture, the required correction and the acceptance check. `OWNER_BLOCKER` only for genuine owner
decisions (scope/semantic changes, spec conflicts, unavailable build/review capability), not for
ordinary defects.

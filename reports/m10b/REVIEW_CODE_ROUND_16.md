I'll start by orienting myself in the repo and reading the required documents.Hash matches. Now let me verify the frozen diff against the live tree and read the gate row.Now let me verify the frozen diff matches the tree under the exclusion list.Diff matches tree exactly (cmp exit 0, same SHA). Untracked `.opencode/` is outside the frozen diff. Now the round-15 fixes.Round-15 F1 text now matches the code branches. Let me verify F2 mechanically — every backticked `test*` token in the five reports must resolve to a `void` definition.Now let me review the verifier and passes directly.## Verdict

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 2
FINDINGS: M10b-R16-F1 (reports/m10b/PROPOSAL.md:242,247,280,295,328),
          M10b-R16-F2 (reports/m10b/RESEARCH_RECORD.md:83-85; src/ssa/opt.cpp:76-78)
EVIDENCE: reports/m10b/{FIXES_CODE_ROUND_15.md,CODE_REVIEW_REQUEST.md,M10B_IMPLEMENTATION.md,
          RESEARCH_RECORD.md,TRACEABILITY.md,PROPOSAL.md,M10B.diff,mutations.sh,mutations.log,
          mutation-labels.txt,checks.tsv,test_counts.tsv,byte_equality.tsv,pipeline-O1.txt,pipeline-O2.txt}
```

The round-15 fixes **F1 and F2 themselves pass** (evidence below). The two findings are remaining
document/artifact disagreements of the same family, found while re-checking the whole diff.

---

## Round-15 F1 — alias descriptions

Verified each case against the code branches (`Alias aliasOf(const SsaInst&, const SsaInst&)`,
`src/ssa/opt.cpp:2316-2332`), not against the prose:

| PROPOSAL §5.1 case | Code (`src/ssa/opt.cpp`) | Test (`tests/unit/ssa_opt_test.cpp:2804-2823`) | §4:75 / §7:138-141 / TRACEABILITY:28-30 |
|---|---|---|---|
| different slots | `:2320-2322` `left.slot != right.slot` → `NoAlias` | `third` slot 1 vs `second` slot 0 → `NoAlias` | agree |
| same slot, disjoint | `:2323-2327` `!overlap` → `NoAlias` | `low` off 0 w 4 vs `high` off 4 w 4 → `NoAlias` | agree |
| same slot, partial overlap | `:2328-2331` fall-through → `MayAlias` | `first` off 0 w 4 vs `second` off 1 w 2 → `MayAlias` | agree |
| same slot, identical range+width | `:2328-2330` → `MustAlias` | `first` vs identical → `MustAlias` | agree |
| unproven / non-memory | `:2317-2319` → `MayAlias` | `constInt` vs `second` → `MayAlias` | agree |

Width mismatch is exercised by the same partial-overlap pair (off 0 w 4 vs off 1 w 2) and is stated in
§4/§7. §7's "five cases" plus "the two `MayAlias` rows" is loose wording for a six-row §5.1 table, but
every behaviour is enumerated and the two asserted `MayAlias` pairs are exactly partial overlap and
unproven — not false, so not a finding. **F1: fixed.**

## Round-15 F2 — test tokens

Scripted every backticked `` `test\w*` `` token in the five reports (`M10B_IMPLEMENTATION.md`,
`RESEARCH_RECORD.md`, `TRACEABILITY.md`, `CODE_REVIEW_REQUEST.md`, `PROPOSAL.md`): 35 occurrences,
20 distinct test names, **all 20 resolve to `void` definitions** in `tests/unit/ssa_opt_test.cpp`.
The only non-resolving token is the prose word `tests` at `M10B_IMPLEMENTATION.md:83` ("all `tests` names
resolve to real test functions"), not a test name. No stale test name survives. **F2: fixed.**
(`testUseAfterMove` is defined in both `tests/unit/closure_test.cpp:162` and
`tests/unit/ownership_test.cpp:226`; pre-existing, unrelated.)

---

## Findings

### M10b-R16-F1 — MINOR — PROPOSAL claims an `alias default` mutant that does not exist

- **File:line:** `reports/m10b/PROPOSAL.md:242`, `:247`, `:280`, `:295`, `:328`.
- **Spec reference:** `reports/m10b/PROPOSAL.md` §6 mutation list and §7.3 acceptance criterion 3
  ("§6 fixtures per §5.1 row plus the `alias default` mutant"); §9.3 "the `alias default` mutation pin";
  `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:78`.
- **Evidence:** `grep -n alias reports/m10b/mutations.sh reports/m10b/mutation-labels.txt` returns only
  `alias-must-may` (`mutations.sh:114-118`, `mutation-labels.txt:1`) plus three barrier mutants that call
  `aliasOf`; `mutations.log:22` shows `alias-must-may` killed on the **MustAlias** assertion
  (`ssa_opt_test.cpp:2820`). No `alias default` label appears in `mutations.sh`, `mutation-labels.txt`,
  `mutations.log` or any gate log. The default `MayAlias` return (`src/ssa/opt.cpp:2331`) is asserted by
  `testAliasModel` (`:2811`, `:2822`) but is not mutation-pinned. The proposal states the mutant exists
  and "injects a synthetic unproven pair"; the delivered harness has 46 mutants and none of them flips
  the default branch.
- **Correction:** add `run_mutant alias default` mutating the final default
  `return Alias::MayAlias;` (`src/ssa/opt.cpp:2331`, unique context ending the function) to `NoAlias`
  (or `MustAlias`), append the label to `reports/m10b/mutation-labels.txt`, rerun
  `reports/m10b/mutations.sh` to regenerate `mutations.log` (47 killed, 0 survived), and update the
  count 46→47 at `M10B_IMPLEMENTATION.md:105`, `CODE_REVIEW_REQUEST.md:32`, `:74`,
  `RESEARCH_RECORD.md` (46 references) and the §5 breakdown. If the owner prefers to keep 46, amend the
  approved proposal (§6/§7.3/§9.3) to name `alias-must-may` and drop the synthetic-pair sentence — that
  is an owner decision, not an implementer edit.
- **Acceptance:** `grep -x 'alias default' reports/m10b/mutation-labels.txt | wc -l` = 1;
  `grep -c 'MUTANT alias default killed' reports/m10b/mutations.log` = 1; label list, script labels and
  log labels all 47; `mutation-count` gate row PASS; all docs state 47; full gate PASS.

### M10b-R16-F2 — MINOR — alias decision rule and contract string omit the disjoint-range case

- **File:line:** `reports/m10b/RESEARCH_RECORD.md:83-85`; `src/ssa/opt.cpp:76-78` (alias contract
  `m10b.alias.1`).
- **Spec reference:** `reports/m10b/PROPOSAL.md` §5.1 row 2 (same slot, disjoint → `NoAlias`), mirrored in
  `M10B_IMPLEMENTATION.md:75` and `TRACEABILITY.md:29`.
- **Evidence:** the code's disjoint branch `src/ssa/opt.cpp:2323-2327` returns `NoAlias` and
  `tests/unit/ssa_opt_test.cpp:2814-2817` asserts it. The research decision rule lists only
  identical → `MustAlias`, "same slot, other overlapping ranges" → `MayAlias`, distinct slots →
  `NoAlias`, non-memory → `MayAlias`; a disjoint pair is none of these. The contract string says
  "identical accesses of one slot are MustAlias, other overlapping accesses of one slot are MayAlias and
  distinct slots are NoAlias", leaving disjoint unstated. Both under-describe a branch the round-15 F1
  fix added to §4/§7/TRACEABILITY.
- **Correction:** add "disjoint ranges of one slot are NoAlias" (and keep the default clause) to
  `RESEARCH_RECORD.md:83-85` and to the alias contract text at `src/ssa/opt.cpp:77-78`. No code
  behaviour changes.
- **Acceptance:** both strings enumerate distinct slots, disjoint, overlap, identical and unproven;
  `grep` shows the disjoint clause; `testAliasModel` unchanged and green; full gate PASS.

---

## Everything else re-verified (all hold)

| Check | Result | rc |
|---|---|---|
| `reports/m10b/M10B.diff` SHA-256 = `c87196fe…5c19629` = `.sha256` | match | 0 |
| Gate row 103 `git diff HEAD` under exclusion list \| `cmp - M10B.diff` | identical | 0 |
| `git diff HEAD -- spec SCOPE.md` | empty (no spec/SCOPE edit) | 0 |
| HEAD | `578c1ae` (M10a) | 0 |
| Untracked outside diff | only `.opencode/`; no stray files in diff | 0 |
| Fresh scratch build (`/dev/shm`, clang 19.1.7 Release) | configure + ninja + ctest 21/21 | 0 |
| Memory differential fixture O0/O1/O2 | emit + clang link, stdout `9` each | 0 |
| `pipeline-O1.txt` / `pipeline-O2.txt` | 9 / 24, exactly `src/ssa/opt.cpp:2824-2859` | 0 |
| `checks.tsv` | 102 rows, all PASS, one log per row, no gaps | 0 |
| `test_counts.tsv` | 9 configurations × 21, all 0 failed | 0 |
| `byte_equality.tsv` | 48/48 `equal=yes` | 0 |
| `mutations.log` | 46 labels, all `killed rc=134`, 0 "no diagnostic captured" | 0 |
| Gate rows vs M10 `checks.tsv` | 93 common rows, 0 changed commands; 2 rows split (`opt-dump-contract-o1/-o2`) | 0 |
| Contracts | 21 contracts; all 13 quoted test names resolve | 0 |
| Gate logs | `opt-contracts` pins 7 ids; dump rows diff the 9/24 fixtures; memory differential asserts stdout 9 | 0 |
| Full `reports/m10b/run_checks.sh` | **not re-run** (watchdog) — rows/logs audited, components above reproduced | n/a |

**Code review:** re-read the memory model (`SsaSlot`/`SsaAggregate`), V1–V11
(`src/ssa/ssa.cpp:380-560`, dominance `:835-905`), the six passes
(`src/ssa/opt.cpp:2428-2810`), typed projection (`src/ssa/typed.cpp:2616-2850`) and LLVM emission
(`src/llvm/llvm_ir.cpp:74-196`). No code defect found: addresses cannot escape, slots are allocated
exactly once, accesses are field-exact and in bounds, the quoted line is overflow-safe, promotion
requires one dominating store, DSE/forwarding/CSE are call-barriered, LICM loads are non-trapping and
alloca-backed, SROA preserves offsets/initialization, and the byte-equality rows are consistent with no
source program using slots.

**Not re-executed / residual risk:** I did not run the full 102-row script or the 46-mutant harness
under the watchdog; the gate claims rest on the audited logs plus the independently reproduced build,
tests, fixture and static stage/fixture comparison. The failed `--dump-passes` probe above was my own
invocation error (rc 2, missing `build` subcommand), not a repository defect.

What I skipped: the proposal-review history text and old workload sources. Risk: low — the two findings
are documentation/evidence-accounting fixes, not behavioural defects.
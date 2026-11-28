# M10b — Fixes for round-5 review

Findings from `reports/m10b/REVIEW_CODE_ROUND_5.md` (0 critical, 0 major, 4 minor). No production
miscompile was reported; the round was about evidence honesty and test infrastructure.

| Finding | Root cause | Fix | Pin |
| --- | --- | --- | --- |
| F1 — `ssa-opt-test-count` compared only counts, so a dropped registration plus a duplicated one passed; two documents claimed it pinned registration by name | The row used two `grep -c` counts | Row replaced by `ssa-opt-test-registration`: extracts `run("<name>", …)` and `void test…` names, requires every registration to be unique and the two sorted name sets to be identical (`cmp -s`); `M10B_IMPLEMENTATION.md` and `FIXES_CODE_ROUND_4.md` corrected | Counterexample reproduced and now rejected: deleting `run("testSlotPromoteRejectsLoadBeforeStore", …)` and duplicating `run("testAliasModel", …)` makes the row fail (exit 1); the unmodified suite has 57 unique registrations matching 57 definitions |
| F2 — no gate row tied the mutation harness to its log, so deleting a mutant silently shrank the evidence | Counts were only derived in prose | New row `mutation-count` compares `grep -cE "^(run_mutant|disable_pass|disable_check) " reports/m10b/mutations.sh` with `grep -c "^MUTANT .* killed" reports/m10b/mutations.log`; `M10B_IMPLEMENTATION.md` corrected to six `disable_pass` entries plus the separate inline-refusal mutant | Deleting `disable_pass no-slot-promote …` leaves 30 calls against 31 killed entries and the row fails (verified) |
| F3 — `addAggregate` packed fields without per-field alignment, so `{Bool,I32}` and `{I32,Bool,I32}` could not be built; no fixture covered Bool-first, three-field, one-field, zero-field or a Unit-result store | Test helper bug (`offset += width`, no `alignUp`) and incomplete matrix | `addAggregate` aligns each field to its own width (canonical V10 layout); new `testTypedProjectionCanonicalAggregates` verifies `{Bool,I32}` (I32 at offset 4), `{I32,Bool,I32}` (offsets 0/4/8), `{I32}`, a Unit-result store function at O2 through the typed projection, and a zero-field aggregate rejected with `SSA aggregate has no fields` | `langc_ssa_opt_tests`, `langc_llvm_memory_tests`, and the Bool-slot mutants (`bool-slot-typed`, `bool-slot-llvm`) still kill |
| F4 — the alias contract comment, `RESEARCH_RECORD.md` and `TRACEABILITY.md` described identical accesses as `MayAlias` while `aliasOf` and the test say `MustAlias` | Documentation drift after `MustAlias` was introduced | All three places now state: identical `(slot, offset, width)` → `MustAlias`; other same-slot overlap → `MayAlias`; distinct slots → `NoAlias`; non-memory operands → `MayAlias` | `testAliasModel` assertions |

## Verification (executed)

- `cmake --build --preset debug`; `./build/debug/langc_ssa_opt_tests` green (includes the new canonical
  aggregate matrix), `./build/debug/langc_ssa_tests` and `./build/debug/langc_llvm_memory_tests` green.
- `ssa-opt-test-registration` logic exercised on the reviewer's counterexample (fails) and on the real
  suite (passes, 57 = 57 unique names).
- `mutation-count` logic exercised with a deleted `disable_pass` line (fails); real harness: 31 calls,
  31 killed entries.
- Full gate `reports/m10b/run_checks.sh` re-run after the fixes: see `reports/m10b/checks.tsv`.

## Limitations unchanged

The Bool/mixed/aggregate matrix is IR-level: the source language still has no slot or aggregate syntax,
so these shapes are exercised through the SSA verifier, the typed projection and the LLVM emitter, not
through source programs. No runtime-performance claim is made.

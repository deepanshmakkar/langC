# M10b — Fixes for round-6 review

Findings from `reports/m10b/REVIEW_CODE_ROUND_6.md` (0 critical, 1 major, 6 minor). Round 6 found no
miscompile: its own 9 adversarial programs × O0/O1/O2 → typed projection → LLVM → execute all matched
hand-computed outputs. The findings were gate rows and documents that could pass without doing their
job, plus stale text.

| Finding | Root cause | Fix | Pin |
| --- | --- | --- | --- |
| F1 MAJOR — `byte_equality.sh` ignored compiler exit status and hashed missing files (`"" = ""` → `yes`), so `OURS=/bin/false` produced 48 green rows | The loop ran both compilers with `>/dev/null 2>&1` and compared `sha256sum` output unconditionally | Every build is status-checked; a failure writes a `no` row and sets the exit code, and a hash shorter than 64 characters is also a failure | Executed: `OURS=/bin/false bash reports/m10b/byte_equality.sh` → rc 1 with `no` rows; the real run is 48/48 `yes` |
| F2 — `mutation-count` compared counts, so a substituted mutant set passed | The row used two `grep -c` values | Labels are compared as sets: `awk` extracts the label after `run_mutant`/`disable_pass`/`disable_check`, `sed` extracts `MUTANT <label> killed`, duplicates in the harness are rejected and the sorted lists must be identical (`cmp -s`) | Executed: deleting `no-slot-promote` and duplicating `no-load-cse` → row fails; committed data: 31 = 31, 0 duplicates |
| F3 — stale `reports/m10b/logs/ssa-opt-test-count.log` advertised a check the gate no longer runs | A removed row left its log behind | File deleted; the gate's log set now matches `checks.tsv` | `ls reports/m10b/logs` = 101 logs for 101 rows |
| F4 — "observable write" contradicted the approved no-escape semantics (a slot with writes and no loads has no observer) | Wording from before the substrate was closed; the real reason for `!loads.empty()` is that this pass set never removes slot writes | `RESEARCH_RECORD.md`, `research/DECISION_LOG.md` and the unit-test comment reworded to "write with no remaining observer; removal belongs to DCE"; test renamed `testStoreIsDceRoot` | No doc or test name claims a dead slot write is observable |
| F5 — dead `allocaSlots` helper with a misleading name and a third copy of the alloca scan | Leftover after SROA/promotion took over the scan | Function deleted | `grep allocaSlots` empty; build and suites unchanged |
| F6 — dump-contract rows pinned a stage count and a few anchors, so swapping one unanchored stage for a duplicate of an anchored one passed | Rows used `grep -c ";; after"` plus named `grep -q`s | New fixtures `reports/m10b/pipeline-O1.txt` (9 entries) and `pipeline-O2.txt` (25 entries) hold the exact ordered `name (contract)` sequence; the rows now `diff` the dump against them | Executed on the current pipeline (both empty diffs); a dropped `gvn` would shift the sequence and fail |
| F7 — the effect-mismatch diagnostic printed `calling :` and a raw kind number for non-call instructions | The message assumed a callee and used the enum value | `kindName()` helper added; the callee is printed only for `Kind::Call` and the instruction kind is named | Message now reads `… in <fn>, Load: declared 0 expected ReadMemory` |

## Verification (executed)

- `cmake --build --preset debug`; `langc_ssa_opt_tests`, `langc_ssa_tests`, `langc_llvm_memory_tests` green.
- `reports/m10b/mutations.sh`: 31 mutants, all killed, harness rc 0 (`reports/m10b/mutations.log`).
- Gate rows re-executed individually: `opt-dump-contract-o1/o2` (ordered diff), `mutation-count`
  (label-set comparison, counterexample rejected), `m10b-byte-equality` (counterexample rejected).
- Full gate re-run after the fixes: `reports/m10b/checks.tsv`.

## Mutation-harness robustness (found while re-running the gate)

Re-running `reports/m10b/mutations.sh` after an interrupted gate left `src/ssa/opt.cpp` mutated
(`dce` lost its alloca root, so `testDceKeepsAlloca` failed afterwards). Two harness defects caused
this: a single shared `$SCRATCH/backup` was restored per mutant, so a backup taken from an
already-mutated tree made the "restore" a no-op; and the restore loop used the variable name `file`,
which bash's dynamic scoping resolved to `run_mutant`'s local `file`, silently redirecting every
mutant to the last mutated file (`src/llvm/llvm_ir.cpp`) — visible as 29 `APPLY-FAILED` entries.

Fixes: pristine per-file originals are captured once into `$SCRATCH/original` before any mutant
runs; `restore_sources` restores from those copies and is also installed as an `EXIT/INT/TERM`
trap, so an interrupted run cannot leave the tree mutated; its loop variable is renamed `target`.
A pre/post `md5sum -c` of the four mutated sources confirms the harness leaves the tree byte-identical,
and the 29 spurious `APPLY-FAILED` results are gone (31 killed, 0 failed).

## Limitations unchanged

All M10b evidence is IR-level: no source program uses slots or aggregates. No runtime-performance claim
is made; the byte-equality rows show M10a behaviour is preserved, not that M10b is faster.

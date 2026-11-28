# M10b code review round 11 — fixes

Reviewer run `del_mwz61fwm_00se`, fresh context, model `opencode-go/deepseek-v4.1-flash`, thinking
`max`. Verdict read from its inline output (it could not write report files):

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 6
FINDINGS: F1 src/ssa/ssa.cpp:542,576-585; F2 src/ssa/ssa.cpp:330-345;
          F3 reports/m10b/M10B_IMPLEMENTATION.md:28,31-41;
          F4 reports/m10b/M10B_IMPLEMENTATION.md:84, research/DECISION_LOG.md:104,
             reports/m10b/mutations.log, reports/m10b/mutations.sh:68;
          F5 src/ssa/opt.cpp:99-103,2508-2516 + reports/m10b/M10B_IMPLEMENTATION.md:57;
          F6 tests/unit/ssa_opt_test.cpp:2046-2052
```

The reviewer also confirmed as sound: promotion dominance direction, address-class closure, effect
equality, call/writer barriers (including the merged `memoryWriter(prior) && aliasOf(...)` form),
SROA, typed/LLVM projection, in-pipeline DSE, the four round-10 fixtures failing on their own
assertions, the five round-10 mutants, the gate counts (102 rows/102 logs, 9x21, 48/48, O1 9 / O2
24), and scope (no `spec/`, no `SCOPE.md`, no M11, no change to `578c1ae`). Its SHA-256 check of
`reports/m10b/M10B.diff` matched.

| # | Severity | Finding | Fix |
| --- | --- | --- | --- |
| F1 | MINOR | `verify` rejects a duplicate alloca but not a slot with **no** alloca | `src/ssa/ssa.cpp`: after the alloca scan, every slot must be allocated, diagnostic `SSA slot has no alloca`. Negative `rejects("SSA slot has no alloca", ...)` in `testVerifierMemoryRules` (a declared, unallocated slot); mutant `no-slot-alloca` |
| F2 | MINOR | `program.call_effects` never validated program-wide: out-of-range and duplicate entries for uncalled functions were ignored | `src/ssa/ssa.cpp`: `verify` scans the table first — `SSA effect declaration function out of range`, `SSA duplicate effect declaration`. Negatives `far` (index 9) and `uncalled_duplicate` in the call-effect test; mutants `no-effect-range`, `no-effect-duplicate` |
| F3 | MINOR | V-table in `M10B_IMPLEMENTATION.md` numbered V1 twice and shifted V2–V11 | One row per proposal rule: V10 is the canonical-layout clause (own diagnostic), V11 is exact-field access; the call-effect completeness rules are described as part of V1's metadata contract |
| F4 | MINOR | three mutant kills logged `no diagnostic captured` (randomized test prints via `fprintf` + `abort`) | `mutations.sh` reason grep extended with `memory iteration|missing diagnostic|SSA `; log regenerated, `grep -c "no diagnostic captured" reports/m10b/mutations.log` = 0 |
| F5 | MINOR (latent) | DSE's contract still claimed a read barrier the code no longer has; the barrier is unreachable only because `store-forward` runs immediately before | Contract precondition and argument restated with that stage-order precondition (and why it makes a read check unnecessary), code comment aligned, implementation table row updated |
| F6 | MINOR | randomized test comment claimed per-pass firing that is not asserted | Comment now says the drop counters prove the pipeline still rewrites memory, not that each pass fires |

## Consequence accepted by these fixes

The global `call_effects` scan in F2 makes the duplicate arm inside `effectsFor` unreachable, so it
was deleted (verifier owns table uniqueness) and the mutant `call-duplicate-not-thrown` was removed
with it: 45 mutants became 46 minus one, i.e. **46 mutants, 46 killed, 0 survived**
(`reports/m10b/mutations.log`). `44 mutants` references elsewhere were updated to 46.

## Evidence after the fixes

- `cmake --build build/debug` rc 0; `build/debug/langc_ssa_opt_tests` rc 0; `build/debug/langc_ssa_ir_tests` rc 0.
- `bash reports/m10b/mutations.sh` rc 0, 46/46 killed, no `SURVIVED`, no `no diagnostic captured`.
- Full gate: `bash reports/m10b/run_checks.sh` rc 0, 102/102 PASS (see `reports/m10b/checks.tsv`).
- Frozen diff regenerated, hash in `reports/m10b/M10B.diff.sha256`.

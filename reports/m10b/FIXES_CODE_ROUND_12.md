# M10b code review round 12 — fixes

Reviewer run `del_mwz9hojh_rpys` (resumed from `del_mwz8njlg_zzuv`, killed by the harness
watchdog during a silent 9-configuration gate run), fresh context, `opencode-go/deepseek-v4.1-flash`,
thinking `max`. Verdict read from its inline output:

```text
MILESTONE: M10b — round 12
VERDICT: NEEDS_CHANGES (0 CRITICAL / 0 MAJOR / 7 MINOR)
```

It confirmed the round-11 **code** changes are sound (program-wide `call_effects` scan, slot
completeness, DSE barrier; probes P1-P6 could not break them), 46/46 mutants killed, 102/102 gate
rows, 48/48 byte equality, O1 9 / O2 24 stages, and scope. All seven findings are document or test
scaffolding accuracy defects.

| # | Severity | Finding | Fix |
| --- | --- | --- | --- |
| F1 | MINOR | V-table still not one row per proposal rule: canonical layout in V2 and V10, exact-field in V6 and V11; V10 named the wrong diagnostic; proposal V7 (type domain) absent; V1 missed the `value_class` size clause | Rewrote `M10B_IMPLEMENTATION.md` §2 as exactly V1-V11 in proposal order, one rule each, with the real diagnostics: V1 metadata (`value_class` size, ranges, effect equality, table uniqueness/range), V2 alloca shape and slot identity, V3 dominance, V4 binding, V5 bounds, V6 width, V7 domain, V8 typing, V9 class closure and positions, V10 canonical layout (`SSA aggregate layout is not canonical`, `SSA slot aggregate layout mismatch`), V11 exact field |
| F2 | MINOR | `uncalled_duplicate` fixture duplicated the entry of index 1, which *is* called, so it did not pin the program-wide scan | The fixture now declares a second callee `"unused"` (index 2) that no call site references and duplicates *its* entry; only the `verify` scan can reject that |
| F3 | MINOR | "store-forward runs immediately before DSE" was false: `load-cse` sits between them (`reports/m10b/pipeline-O2.txt`), and the comment cited "V8" for the no-overlap property (V5/V6/V11) | Contract precondition, contract argument, source comment and the implementation table now say store-forward runs earlier in the O2 pipeline with only `load-cse` (which removes loads) between them, and cite V5/V6/V11. No code change: the semantic guarantee holds because both stages share the `memoryWriter && alias != NoAlias` barrier |
| F4 | MINOR | "fourteen `disable_check` rule mutants" was stale (17 after round 11) | Count replaced |
| F5 | MINOR | "The three declaration failures are distinct diagnostics" stale (five cases, four distinct diagnostics) | Reworded |
| F6 | MINOR | Wrong rule references: `ssa.cpp` comment tagged the table scan "(V11)" (V11 is exact-field); `DECISION_LOG.md` claimed "one entry per function" although an uncalled function may have none (probe P2) | Comment points at V1 and states the absence rule; the decision entry says "at most one entry per function, absence diagnosed at each call"; `TRACEABILITY.md` capability map re-pointed to V1/V2/V4/V5/V6/V7/V8/V9/V10/V11 |
| F7 | MINOR | `TRACEABILITY.md` said the randomized test asserts "that transformations actually fire" | Reworded to the round-11 F6 wording: the drop counters prove the pipeline keeps rewriting memory, not that each pass fires |

## Evidence after the fixes

- `cmake --build build/debug` rc 0; `build/debug/langc_ssa_opt_tests` rc 0.
- `bash reports/m10b/mutations.sh` rc 0, 46/46 killed, no `SURVIVED`, no `no diagnostic captured`.
- Full gate `bash reports/m10b/run_checks.sh` rc 0, 102/102 PASS (`reports/m10b/checks.tsv`).
- Frozen diff regenerated; hash in `reports/m10b/M10B.diff.sha256`.

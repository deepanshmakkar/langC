I'll start by verifying the diff identity and reading the evidence.Diff identity verified (hash matches, no unstaged changes). Now the review chain:MILESTONE: M5
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 1
FINDINGS: M5-20 `tests/unit/ownership_test.cpp:842-881`; `reports/m5/FIXES_ROUND_3.md:5`
EVIDENCE: `reports/m5/M5.diff` (sha256 recomputed, matches `288c3b474dc32c313cdddb32e9c55daffbf8862725caa559e0b0c023ccd75c65`), `reports/m5/checks.tsv` (61 PASS), `reports/m5/test_counts.tsv` (9 configs × 15/15), `reports/m5/run_checks.out`, `reports/m5/logs/`, `reports/m5/REVIEW_ROUND_3.md`, `reports/m5/FIXES_ROUND_3.md`; independent fresh build/ctest in 10 configurations (clang/gcc × debug/release/asan/ubsan, plus clang/gcc asan-ubsan), all 15/15; targeted ASan/MIR probes and mutation runs described below.

### M5-20 — Parameter-lowering regression test is missing; fix report overstates it
**Severity:** MINOR
**file:line:** `tests/unit/ownership_test.cpp:842-881` (`testLoweredBindingsImmutable`), `src/mir/mir.cpp:31-35`, `reports/m5/FIXES_ROUND_3.md:5`
**Spec:** `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` §M5; `02_OWNERSHIP_AND_BORROW_CHECKER.md` §3.1, §10 (E0409); `reports/m5/REVIEW_ROUND_3.md` M5-15 correction/acceptance.

**Evidence:**
- The test lowers `local_count = 1` with one `Let` local (id 0) and **no `HirParameter`**. It only asserts `!program.functions[0].locals[0].mutable_binding`; it never lowers a parameter and never produces E0409.
- `FIXES_ROUND_3.md:5` claims “the lowering test carries a parameter and overwrites it, producing E0409.” That is false.
- Reverting the parameter construction in `src/mir/mir.cpp:31-35` to `function_.locals[id] = MirLocal{id, type, name, true};` (with `mutable_binding` defaulting to `true` at `include/langc/mir/mir.h:20`) while keeping the new `mir.cpp:24` loop still leaves all 15 ownership tests green. The parameter-specific regression is therefore unguarded.
- Independent probe of current code: a HIR function with two parameters lowers to `parameter=true`, `mutable_binding=false`; inserting `ConstInt dest=parameter` then analyzing yields exactly one E0409. The code fix is correct; only its regression evidence is missing.
- The let-only test does fail against pre-fix `3d460a` (which left all locals mutable), but that exercises the loop fix, not the parameter-specific aggregate-reset defect.

**Correction:** Extend `testLoweredBindingsImmutable` with a real `HirParameter` (e.g. `local_count = 2`, parameter id 0), assert `locals[0].parameter && !locals[0].mutable_binding`, append a write to the parameter after lowering, and assert the exact E0409 count/message/span. Correct the `FIXES_ROUND_3.md:5` claim.

**Acceptance:** Reverting `src/mir/mir.cpp:31-35` to the aggregate parameter construction makes the ownership test fail; the current tree passes and asserts a lowered-parameter E0409.

### Recheck of other round-3 findings
- **M5-15 code:** confirmed fixed — lowered parameters are immutable; parameter overwrite yields E0409 (probe).
- **M5-16:** `{U,M}` emits “possibly moved”, the moved-path label/span, and no false “initialized on only some incoming paths” note; move+drop joins emit both exact predecessor notes (`value moved at [10,20)` / `value destroyed at [30,40)`); destroyed E0402 label span is exactly `[30,40)`.
- **M5-17:** parameter metadata is validated in both directions; storage/drop whole-local ids are checked centrally; verifier local indexing is guarded; projected/out-of-range MIR is rejected with controlled messages. Forward metadata direction has no direct mutation guard, but round-3’s acceptance case (local flag absent from `function.parameters`) is tested and guarded.
- **M5-18:** disabling each reachable verifier check (StorageLive-on-live, conditional drop without init, overwrite without drop, missing drop before StorageDead, missing drop at return) fails a test; exact messages and span/note assertions are present; duplicate ConstInt coverage is gone. The unconditional-Drop branch is unreachable through `analyzeInitialization` and is documented as defense-in-depth. The return-value-uninitialized branch is likewise unreachable (mutation stays green) and remains an undocumented defense-in-depth check.
- **M5-01..M5-14:** full fresh gate passes in 10 configurations, including M4 end-to-end and lowering with parameters/condition/out locals; no regression from the added validation.
- **Diff identity:** recomputed staged diff equals `reports/m5/M5.diff`; no unstaged changes.
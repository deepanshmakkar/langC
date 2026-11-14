I'll start by verifying the repository state and diff identity, then review the evidence and code.MILESTONE: M5
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 4
FINDINGS: M5-15 `src/mir/mir.cpp:29-30`; M5-16 `src/analysis/ownership.cpp:159-165,285-287`; M5-17 `src/analysis/ownership.cpp:551-555,634`; M5-18 `tests/unit/ownership_test.cpp:539-555,627-643,645-700,722-765`
EVIDENCE: `reports/m5/M5.diff` (sha256 `4fd9fca49db2175562d3e93fb62f6d0ce74dc9e5a1f0f3399de6fba94ec08ba7`), `reports/m5/diff.sha256`, `reports/m5/checks.tsv`, `reports/m5/test_counts.tsv`, `reports/m5/run_checks.out`, `reports/m5/logs/`, `reports/m5/REVIEW_ROUND_2.md`, `reports/m5/FIXES_ROUND_2.md`, `reports/m5/M5_IMPLEMENTATION.md`. Diff identity independently recomputed and `cmp`-identical. Independent source-linked unit run exited 0; mutation and lowered-parameter probes were run manually. `ctest` could not be rerun because `build/debug/Testing/Temporary/LastTest.log.tmp` is on a read-only filesystem; the saved ctest logs show 9 configurations × 15/15.

### M5-15 — lowered parameters are still mutable; E0409 is unreachable
**Severity:** MINOR
**file:line:** `src/mir/mir.cpp:29-30`, `include/langc/mir/mir.h:20`, `tests/unit/ownership_test.cpp:797-834`
**Spec:** `02_OWNERSHIP_AND_BORROW_CHECKER.md` §3.1, §10 (E0409); `SCOPE.md:198`; M5 gate; contradicts `FIXES_ROUND_2.md:5` and `M5_IMPLEMENTATION.md:34`.
**Evidence:** Lowering a HIR function with one parameter produced `param local id=0 mutable=1 needs_drop=0 parameter=1`. Replacing the lowered block with `ConstInt dest=parameter` then `Return` produced `E0409=0 diagnostics=0`. The constructor sets `mutable_binding=false` at `src/mir/mir.cpp:24`, then the parameter aggregate `MirLocal{id, type, name, true}` at `:29-30` resets it to the header default `true`. `testLoweredBindingsImmutable` lowers a parameterless `let` only.
**Correction:** Preserve `mutable_binding=false` when constructing parameter locals (set it after the aggregate, or pass all `MirLocal` fields explicitly). Extend the lowering test with a parameter and a parameter overwrite.
**Acceptance:** The lowered parameter has `mutable_binding=false`; overwriting it yields E0409; the new test fails against the current source.

### M5-16 — mixed-state and destroyed-origin diagnostics remain inaccurate
**Severity:** MINOR
**file:line:** `src/analysis/ownership.cpp:159-165` (merge origin), `:285-287` (static note); consequently `annotatePredecessors` only adds E0402 predecessor notes for `I` states, not differing `M` origins. Tests: `tests/unit/ownership_test.cpp:722-765`.
**Spec:** §3.2 mixed-state predecessor labels; §10 diagnostic origin/conflicting-access labels; M5-16.
**Evidence:** For `{U,M}`, the exact output is:
```text
E0401: `x` is possibly moved
  label [10,20): value moved here
  note: the local is initialized on only some incoming paths
  note: incoming edge from block 1 is not definitely initialized
  note: incoming edge from block 2 is not definitely initialized
```
No predecessor contributes `I`; the static note is misleading. Separately, a join with one path moving `x` (`[10,20)`) and another dropping it (`[30,40)`) emits only `E0402` with `label [10,20): value moved here`; `merge` keeps only the left `M` origin, so the destroyed path’s exact span is lost.
**Correction:** Only emit “initialized on only some incoming paths” when `kInitialized` is actually present; for `{U,M}` say moved/uninitialized. Preserve multiple `M` origins or add E0402 predecessor notes for moved/destroyed predecessors, including exact spans.
**Acceptance:** `{U,M}` produces no false initialization note; a move+drop join identifies both the move and destroyed origins/spans; tests assert exact notes/spans and fail without the fix.

### M5-17 residual — parameter metadata and storage/drop local IDs are incompletely validated
**Severity:** MINOR (the original projected/non-local silent-whole-local defect is fixed)
**file:line:** `src/analysis/ownership.cpp:551-555` (only listed parameters are checked), `:634` (unchecked `function.locals[local]`), validation around `:574-585`; tests `tests/unit/ownership_test.cpp:346-360`, `:577-595`.
**Spec:** §2 place/local IDs; §4.3 whole-local storage/drop; §9.2 verifier completeness; M5-17.
**Evidence:** `testParameterDropsReverseOrder` and `testDropFlags` call `addLocal(..., parameter=true)` but never populate `function.parameters`; `validateFunction` accepts this although the reverse mapping is inconsistent. `validateFunction` validates `Move` local IDs but not `StorageLive`/`StorageDead`/`Drop`/`DropIfInitialized` local IDs; the verifier indexes `function.locals[local]` directly at `:634`. Projected/non-local storage and drop are correctly rejected at `:574-585` and tested for Drop.
**Correction:** Validate parameter metadata in both directions; validate whole-local IDs for storage/drop instructions centrally in `validateFunction`; guard the verifier index. Update parameter tests to register `function.parameters`.
**Acceptance:** A `parameter=true` local absent from `function.parameters` is rejected; `StorageDead`/`Drop` with an out-of-range local is rejected with a controlled error; tests use realistic parameter metadata.

### M5-18 — verifier negative tests and exact diagnostic assertions are incomplete
**Severity:** MINOR
**file:line:** `src/analysis/ownership.cpp:626-657`; `tests/unit/ownership_test.cpp:539-555,627-643,645-700,722-765`.
**Spec:** §9.2 post-drop verifier; M5 quality-gate requirement that removing a check fails a test.
**Evidence:** Disabling each reachable verifier check at `:628` (`StorageLive` on live), `:642-645` (`DropIfInitialized` without initialized path), and `:654-657` (missing drop before overwrite) leaves all unit tests passing. `testDestroyedOriginLabel` does not assert the span; `testMaybeMovedOriginLabel` asserts only the message substring and non-empty labels; `testImmutableWrites` duplicates the ConstInt case already covered by `testImmutableWriteKinds`. The unconditional-Drop branch at `:638-641` is not reachable through `analyzeInitialization` because `checkBlock` already reports E0401/E0402; it is defense-in-depth and needs either direct verifier exposure or documentation, not a misleading “all checks tested” claim.
**Correction:** Add negative tests for the three reachable verifier branches and assert exact exception messages; add exact span/note assertions for destroyed and `{U,M}` origins; add non-local storage/drop cases; merge or justify the duplicate `testImmutableWrites`.
**Acceptance:** Removing each reachable check makes its corresponding test fail; diagnostics assert exact spans/notes, not just non-empty labels; no duplicate test is presented as distinct coverage.

Recheck: M5-01..M5-14 are fixed except the M5-16 diagnostic residuals above; M5-19 is fixed (`testOverwriteAfterRead` confirms a distinct needs-drop temporary, two inserted drops, and order `{x,x}`). M5-17’s projected/non-local serialization defect is fixed: `validateFunction` throws before the verifier, and projected Drop is tested.
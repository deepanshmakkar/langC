MILESTONE: M4
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 4
FINDINGS: M4-R3-01, M4-R3-02, M4-R3-03, M4-R3-04
EVIDENCE: `reports/m4/{README.md,REVIEW_REQUEST.md,checks.tsv,test_counts.tsv,run_checks.out,logs/}`, `reports/m4/REVIEW_ROUND_{1,2}.md`, `reports/m4/FIXES_ROUND_{1,2}.md`, plus independent build/probes below.

## Gate verification

- Diff identity confirmed: `reports/m4/M4.diff`, 100 files, 227,223 bytes, sha256 `3bd06d4232515fd4cb0267f0f9e88e4e9b57c949b9241a29c6db8dd652c01450`; reverse-apply check rc 0.
- Fresh debug build from a copy of the reviewed tree: 43 targets, `ctest --preset debug` → `100% tests passed, 0 tests failed out of 14`, rc 0. CTest includes `langc_m4_e2e` and `langc_m4_differential` (`CMakeLists.txt:240-247`).
- Reported evidence is consistent: 60/60 checks, 9 configurations × 14/14, e2e 51/51, differential 9/9.
- Independently confirmed: PIE `DYN` ELF; typed unary call `%v1 = call i32 @langc_rt_neg_i32(i32 %v0)`; wrapper `int main(int argc, char** argv)`; traps rc132/SIGILL; E0604; JSON E0604 one object; 86401 timeout accepted; `-o` path message; differential 11/11 (9 corpus + two extra probes).
- M4-01..07 and R2-01/02/04 are closed. R2-03 is not fully closed.

## Findings

### M4-R3-01 — MINOR — Round-2 ownership negative tests are absent; fix report overstates evidence

- **File:line:** `tests/unit/ownership_test.cpp:18-19`, `:21-31`; `reports/m4/FIXES_ROUND_2.md:5`.
- **Spec ref:** `reports/m4/REVIEW_ROUND_2.md:25-30` (R2-03 acceptance: non-Copy local + `checkDrops` case, must fail if guard removed); `SCOPE.md:238-255` (explicit verified no-op borrow/drop stages); `SCOPE.md:344-354`.
- **Evidence:** The only `checkDrops` call is on a valid `I32` program (`tests/unit/ownership_test.cpp:18-19`). The injected `Kind(99)` case asserts only `checkBorrowing` rejection (`:21-31`). There is no non-Copy local and no `checkDrops` negative. `grep -rn "checkDrops" tests/` returns only that valid-program call. `FIXES_ROUND_2.md:5` claims both were added. Behavior itself is correct: an independently constructed `Unit` local is rejected by both stages (`checkBorrowing=REJECTED non-Copy local in M4 ownership stage`; `checkDrops=REJECTED ...`), so this is an evidence/acceptance gap, not a runtime defect.
- **Correction:** Add a direct MIR test with a non-Copy local (e.g. `Unit`) asserting both `checkBorrowing` and `checkDrops` throw `non-Copy local in M4 ownership stage`, and a `Kind(99)` case asserting `checkDrops` too. Correct the fix report.
- **Acceptance check:** Removing the non-Copy guard or the stage call makes at least one test fail; both stages are exercised for both negatives; report matches the file.

### M4-R3-02 — MINOR — Large positive `--timeout` values overflow the deadline and time out immediately

- **File:line:** `src/driver/main.cpp:341-342` (`deadline = steady_clock::now() + seconds(timeout_seconds)`), `:351` (deadline comparison).
- **Spec ref:** `spec/compiler_toolchain_spec_v2_1/06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:58` (any positive finite timeout); `SCOPE.md:281-291`.
- **Evidence:** `langc run good.lang --timeout=9223372036854775807` → rc 124 immediately, stderr `error[E0801]: execution timed out after 9223372036854775807 seconds`. `--timeout=86401` works (rc 5), so R2-02’s cap removal is correct, but the deadline arithmetic is not. The duration addition overflows a signed `steady_clock::duration`.
- **Correction:** Saturate the deadline (`time_point::max()` when `timeout_seconds > max-now`) or compare elapsed time with saturation. Avoid forming an overflowing deadline.
- **Acceptance check:** `--timeout=9223372036854775807` runs the quick program and returns its status; 86401 still returns 5; 0 remains rc 2.

### M4-R3-03 — MINOR — `--diagnostic-format=json` is ignored for E0801

- **File:line:** `src/driver/main.cpp:355-356` (hard-coded human E0801), `:362-364` (hard-coded signal text), `:476` (`run_child` receives no diagnostic-format flag).
- **Spec ref:** `SCOPE.md:284-285` (`--diagnostic-format=human|json` supported for check/build/run; JSON emits one object); `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:159` (E0801 is a diagnostic code), `:169` (JSON schema, one object to stderr).
- **Evidence:** `langc run timeout.lang --diagnostic-format=json --timeout=1` → rc 124, stderr is plain `error[E0801]: execution timed out after 1 seconds`; zero JSON objects are emitted. A JSON consumer sees no diagnostic for the only run-time failure class.
- **Correction:** Pass the diagnostic format into `run_child` and emit one schema-v1 JSON object for E0801 (and signal termination), keeping the human path unchanged.
- **Acceptance check:** The command above emits exactly one parseable JSON object containing `E0801`, still rc 124; human mode still prints the existing line; normal runs unaffected.

### M4-R3-04 — MINOR — SSA verifier accepts undefined uses in unreachable blocks, but the emitter still emits them

- **File:line:** `src/ssa/ssa.cpp:423-425` (reachable-only use checks); `src/llvm/llvm_ir.cpp:171-173` (emits every block).
- **Spec ref:** `SCOPE.md:238-255` (project-owned typed SSA + verifier); `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:40-44`.
- **Evidence:** Independent program: `f.result=Unit`, values `{I32,I32}`, entry block `Return`, unreachable block with `Binary dest=1 lhs=0 rhs=0` then `Unreachable`. `ssa::verify` → `verify=ACCEPTED`; emitted IR contains `%v1 = call i32 @langc_rt_add_i32(i32 %v0, i32 %v0)`; `clang++ -x ir -c` fails: `bad2.ll:5:40: error: use of undefined value '%v0'`. The normal builder emits only reachable blocks, so no valid source program is affected.
- **Correction:** Either fully verify unreachable blocks or skip them in `llvm_ir::emit`; add a negative verifier test for undefined use in an unreachable block.
- **Acceptance check:** The probe either fails verification with a definedness error or emits IR that clang accepts; a regression test covers it.

## Summary

The M4 executable path, PIE generation, entry-point rules, trap behavior, SSA reachable-block negatives, and gate counts are independently supported. The milestone cannot pass while R2-03’s required ownership coverage is still missing; the timeout-overflow, E0801-JSON, and unreachable-SSA issues are additional minor correctness/robustness gaps. No owner decision or scope change is required, so this is `NEEDS_CHANGES`, not `OWNER_BLOCKER`. Repository was not modified.
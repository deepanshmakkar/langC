I'll start by inspecting the evidence and the review diff.MILESTONE: M4
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 2  MINOR: 5
FINDINGS: M4-01 `src/llvm/llvm_ir.cpp:95-96`; M4-02 `SCOPE.md:349-353`; M4-03 `src/ssa/ssa.cpp:405`, `src/ssa/ssa.cpp:412-418`; M4-04 `src/driver/main.cpp:306-307`, `reports/m4/checks.tsv:48`; M4-05 `src/driver/main.cpp:270-276`; M4-06 `src/analysis/ownership.cpp:5-11`; M4-07 `tests/m4/end_to_end_test.sh:154-157`
EVIDENCE: `reports/m4/M4.diff` (sha256 `986f479a…`, identical to `git diff 65eaafd`, reverse-applies cleanly); `reports/m4/README.md`; `reports/m4/checks.tsv`; `reports/m4/test_counts.tsv`; `reports/m4/logs/`; `tests/m4/end_to_end_test.sh`; `tests/unit/ssa_test.cpp`

---

## Findings

### M4-01 — MAJOR — unary `-` emits unparsable LLVM IR; every negative literal except `-2147483648` cannot build
- **File:** `src/llvm/llvm_ir.cpp:95-96`
  ```cpp
  out << "  " << value(inst.dest) << " = call i32 @langc_rt_neg_i32(" << value(inst.lhs)
      << ")\n";
  ```
- **Spec:** `SCOPE.md:73-74`, `SCOPE.md:175` (unary `-` is in the accepted subset; checked negation traps on overflow), `SCOPE.md:344-353` (M4 gate: nontrivial programs compile and execute), `spec/.../08_EXECUTION_PLAN_AND_QUALITY_GATES.md:46`.
- **Evidence (reproduced):** `fn main() -> i32 { let x: i32 = 5; return -x; }` — `check` exits 0; `build`/`run` exit 4 with
  ```
  /…/program.ll:13:39: error: expected value token
     13 |   %v1 = call i32 @langc_rt_neg_i32(%v0)
  ```
  `clang++ -x ir` rejects the same file directly, so this is malformed IR, not a driver failure. `let x: i32 = -5;` fails identically; only the directly-negated `i32` minimum is folded to a constant (`%v0 = add i32 -2147483648, 0`) and builds. All other helper calls (binary helpers, user calls, `icmp`) include operand types, so this is a single missing `i32 ` token.
- **Correction:** emit `call i32 @langc_rt_neg_i32(i32 %vN)`.
- **Acceptance check:** build+run `-5`, `-x`, `-(x + 1)`, `return -1;`, and `-2147483648` negation (exit 132); add a negative and positive fixture to `tests/m4/end_to_end_test.sh`, and validate emitted IR for all operators with `clang++ -x ir`.

### M4-02 — MAJOR — the mandated evaluator-vs-compiled corpus comparison is missing
- **File:** `SCOPE.md:349-353` (`Compare reference-evaluator and compiled execution on the same test corpus, including process results and trap behaviour`; gate: `evaluator/LLVM results and traps agree`), `spec/.../08_EXECUTION_PLAN_AND_QUALITY_GATES.md:46`.
- **Evidence:** no evaluator/differential check exists. `grep -rn -i "evaluator\|differential" reports/m4/{README.md,REVIEW_REQUEST.md,checks.tsv}` matches only the format/tidy file lists; `tests/m4/end_to_end_test.sh:115-157` hardcodes expected exit codes; the evaluator is exercised only on its own separate fixtures in `tests/unit/sema_test.cpp:65-111`. `reports/m4/README.md` "Known limits" does not disclose the omission.
- **Consequence:** the shared corpus is exactly what would have caught M4-01; a hand-maintained expected-output list that omits unary minus let a broken operator pass 39/39 and 58/58.
- **Correction:** add a differential test that, for one corpus of programs (values, control flow, recursion, traps), compares `sema::evaluate` results/traps against the built executable's process result (exit code, 128+signal), and record it in `reports/m4/`; include negative literals and unary minus.
- **Acceptance check:** the new test fails on the current tree (M4-01) and passes after the fix; evidence path recorded in `reports/m4/checks.tsv`.

### M4-03 — MINOR — MVP verifier accepts malformed SSA
- **File:** `src/ssa/ssa.cpp:405` (phi incoming dominance reads `definitions[value].block` without checking `.defined` or bounds), `src/ssa/ssa.cpp:412-422` (instruction operands are checked for dominance only, never for intra-block definition order), `src/ssa/ssa.cpp:240-247` (reachability is propagated in block-id order, so a backward edge cannot make a block reachable).
- **Evidence (reproduced):** a probe linked against the built `liblangc_ssa.a` accepts a `phi i32 [ %v1, %entry ]` where `%v1` is never defined (`phi-undefined: ACCEPTED`), and accepts a block whose first instruction uses a value defined by a later instruction (`intra-block-use-before-def: ACCEPTED`). Both would emit invalid IR; an out-of-range phi value indexes `definitions[value]` without a check. `tests/unit/ssa_test.cpp:41-45` covers only one non-phi undefined operand; `reports/m4/README.md` claims "verifier rejects an undefined SSA operand", which is true only for that shape.
- **Correction:** in the phi loop call `require_defined(value, predecessor)` (or check `.defined`/bounds first); check that each operand's defining instruction precedes its use within the same block; bounds-check `function.entry`; add these as negative unit tests.
- **Acceptance check:** the two probe programs throw; new `ssa_test.cpp` cases fail before and pass after.

### M4-04 — MINOR — PIE is implicit and never verified on a produced executable
- **File:** `src/driver/main.cpp:306-307` (link vector is `{LANGC_CXX, wrapper.o, program.o, LANGC_RUNTIME_LIB, "-o", output}`, no `-pie`); `reports/m4/checks.tsv:48` (`readelf -h build/debug/langc` — the compiler binary, not generated output); `reports/m4/logs/elf-header.log` is the same.
- **Spec:** `SCOPE.md:38` "Link through the system GNU-compatible `c++` compiler driver with PIE options"; `SCOPE.md:353` "output is a valid Linux ELF64 PIE".
- **Evidence (reproduced):** a generated program is indeed `ELF64`, `Type: DYN (Position-Independent Executable file)`, `FLAGS_1: PIE` on this host — but only because the distro `c++` defaults to PIE; the gate evidence never inspects a produced binary.
- **Correction:** pass `-pie` explicitly and assert ELF type/flags on a generated executable in `tests/m4/end_to_end_test.sh`.
- **Acceptance check:** e2e fails when PIE flags are stripped and passes with `-pie`; log shows `readelf` on the produced program.

### M4-05 — MINOR — wrapper signature deviates from the specified shape
- **File:** `src/driver/main.cpp:270-276` emits `int main() { return langc_fn_main(); }` / `int main() { langc_fn_main(); return 0; }`.
- **Spec:** `SCOPE.md:108` and `spec/.../01_LANGUAGE_SPEC.md:522` require a C ABI `int main(int argc, char** argv)` wrapper.
- **Correction:** emit the documented signature (`argv` unused) so the wrapper matches the spec text literally.
- **Acceptance check:** generated `wrapper.cpp` contains `int main(int argc, char** argv)`; e2e still passes.

### M4-06 — MINOR — borrow/drop stages exist but are not "verified"
- **File:** `src/analysis/ownership.cpp:5-11` — both functions are empty with explanatory comments; `src/driver/main.cpp:133-134` places them correctly after `verifyInitialization` and before SSA.
- **Spec:** `SCOPE.md:248-250` "explicit, verified no-op stages".
- **Evidence:** no assertion, invariant check or test proves the MIR contains no borrow/drop-bearing constructs; correctness relies on the fact that HIR cannot represent them.
- **Correction:** add a cheap assertion/check (e.g. reject any MIR local/instruction kind outside the Copy-only subset) and a test that fails if a borrow/drop construct is injected.
- **Acceptance check:** injected reference/drop construct is rejected; stage order asserted in a driver test.

### M4-07 — MINOR — M4 e2e suite does not exercise the timeout path or unary minus
- **File:** `tests/m4/end_to_end_test.sh:154-157` — the last checks only validate option rejection (`--timeout=zero`); no check runs a program that actually times out, and no fixture uses unary minus/negative literals or asserts ELF type. `reports/m4/logs/m4-e2e.log` shows 39/39 PASS despite M4-01.
- **Correction:** add a real timeout execution case (`--timeout=1` on exponential recursion → 124 + E0801), a unary-minus/negative-literal case, and an ELF-type assertion; keep the corpus shared with the evaluator comparison (M4-02).
- **Acceptance check:** e2e fails on current tree for the unary-minus case, passes after M4-01; timeout case fails if the timeout loop is removed.

---

## Independently verified (not merely claimed)
- Diff identity: `git diff 65eaafd` equals `reports/m4/M4.diff` (182,927 bytes, matching sha256); `git apply --reverse --check` rc 0.
- `ctest --preset debug` in a scratch copy: **12/12 pass**; `tests/m4/end_to_end_test.sh`: **39/39** on debug, ASan, UBSan and ASan+UBSan builds (rebuilt from source).
- `checks.tsv`: 58 data rows, all `PASS`; `test_counts.tsv` 9 configurations × 12 tests; log contents consistent with that claim (spot-reproduced debug + 3 sanitizer configs).
- CLI/gate behavior verified: `check` without `main` → 0; `build --emit=llvm-ir` without/with ineligible main → 0; `build`/`run` without main → 1 + E0604 (human and JSON); param/bool main → E0604; IR contains only `langc_fn_*` (no synthesized C main); default `a.ll`; `--emit=llvm-ir` emits only that file; exit mapping 300→44, -1→255; traps SIGILL→132 with "terminated by signal 4"; SIGSEGV→139; `--timeout=1` on `fib(40)` → 124 + E0801 in ~1.27 s; `run --timeout` on quick program normal; ASan-generated executable links libasan and runs; runtime traps (div/rem zero, INT_MIN/(-1), add/sub/mul overflow) → 132.
- M1–M3 regressions: `langc_check_contract`, `langc_m2_golden`, `langc_sema_contract`, `langc_m2_fuzz`, `langc_sema_tests` all pass in the scratch build; M2/M3 test edits do not weaken thresholds.
- Pipeline order is correct: `src/driver/main.cpp:131-137` = HIR → MIR → `verifyInitialization` → `checkBorrowing` → `checkDrops` → SSA build → SSA verify.

Skipped: rerunning all nine full configurations and clang-format/clang-tidy (the 58-row log set is internally consistent and the critical ones were reproduced). Risk: M4-01 affects any program using a negative literal or unary minus, not just the fixtures above.
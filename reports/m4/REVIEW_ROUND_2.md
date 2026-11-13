I'll start by orienting in the repo and verifying the claimed evidence artifacts.Diff hash and size match the claim. Verifying the diff actually corresponds to the working tree, then reading the review artifacts.Diff is byte-identical to the working tree (98 files). Now inspecting the actual implementation.MILESTONE: M4 (round 2)
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 4
FINDINGS: R2-01, R2-02, R2-03, R2-04

### R2-01 — MINOR — duplicate diagnostics and two JSON objects on E0604-with-warnings
- **File:** `src/driver/main.cpp:405-407` and `src/driver/main.cpp:414-418` (build); `src/driver/main.cpp:452-454` and `src/driver/main.cpp:459-463` (run)
- **Spec:** `SCOPE.md:284-285`, `spec/compiler_toolchain_spec_v2_1/06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:169` — JSON diagnostics emit **one** JSON object.
- **Evidence (reproduced):** with
  ```lang
  fn unused_helper(param: i32) -> i32 { 1 }
  fn main() -> bool { true }
  ```
  `langc build dup.lang --diagnostic-format=json` returns 1 and writes **two** JSON documents (first has only W0001; second repeats W0001 plus E0604); a JSON decoder yields 2 objects `[1, 2]` diagnostics. Human mode prints the W0001 block twice (identical span). Cause: warnings are printed before the entry-point check, then the same vector is printed again with E0604 appended.
- **Correction:** move the W0001 print after `has_eligible_main` succeeds, or append E0604 first and print the collected vector exactly once on both paths.
- **Acceptance check:** the command above emits exactly one JSON object (and one W0001 in human mode) while still returning 1 with E0604.

### R2-02 — MINOR — `--timeout` has an undocumented 86400-second cap
- **File:** `src/driver/main.cpp:493-495`
- **Spec:** `SCOPE.md:281-282` and `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:58` — any positive finite value must be accepted.
- **Evidence:** `langc run p.lang --timeout=86401` → exit 2; value is positive and finite, so the rejection contradicts the contract (also `has_timeout` at `src/driver/main.cpp:75` is set but never read).
- **Correction:** parse with `std::from_chars` into a wide integer and only require `> 0`; remove the arbitrary cap (or obtain an owner decision to amend the spec, which would be an `OWNER_BLOCKER`).
- **Acceptance check:** `--timeout=86401` is accepted and applied to the child; `--timeout=0` still exits 2.

### R2-03 — MINOR — negative unit tests do not cover the corrected verifier/ownership contract
- **File:** `tests/unit/ssa_test.cpp:10-97`, `tests/unit/ownership_test.cpp` (whole file)
- **Spec/gate:** round-1 corrections `reports/m4/REVIEW_ROUND_1.md:37` ("bounds-check `function.entry` ... add these as negative unit tests") and `:57-58` (injected construct + stage coverage); `SCOPE.md:248-250`, `SCOPE.md:344-354`.
- **Evidence:** the code has the checks and I confirmed by probe that entry-out-of-range, phi-value-out-of-range, branch-target-out-of-range, phi-from-non-predecessor, non-Copy local (both stages) and kind=99 (both stages) are rejected. But `ssa_test.cpp` only asserts undefined operand, undefined phi input and intra-block use-before-def; `ownership_test.cpp` injects only `kind=99` and asserts only `checkBorrowing`. No saved test covers entry/out-of-range or `checkDrops`/non-Copy rejection, so the evidence trail is weaker than the round-1 correction required.
- **Correction:** add the two SSA asserts and a non-Copy-local + `checkDrops` case to `ownership_test.cpp`.
- **Acceptance check:** each new case fails when its guard is removed and passes on the reviewed tree.

### R2-04 — MINOR — misleading `-o` missing-value diagnostic
- **File:** `src/driver/main.cpp:512-515`
- **Evidence:** `langc build dup.lang -o` prints ``langc: `-o` is only valid for build`` although the command is `build`; the actual error is a missing PATH.
- **Correction:** split the two conditions: missing argument → "`-o` requires a path"; wrong command → existing message.
- **Acceptance check:** the missing-path invocation reports the path requirement; `langc check f.lang -o x` still reports the command restriction.

### Independently verified (not merely claimed)
- Diff identity: `git diff 65eaafd…` byte-identical to `reports/m4/M4.diff` (215,765 bytes, 98 files, sha256 `45065bce…`); reverse-apply rc 0.
- Clean scratch rebuild: `ctest --test-dir build/debug` → 14/14 pass, including `langc_m4_e2e` (44 checks) and `langc_m4_differential` (9 checks).
- M4-01: `src/llvm/llvm_ir.cpp:95-96` emits `call i32 @langc_rt_neg_i32(i32 %vN)`; `-5` → 251, `-(x+1)` → 250, min negation traps (132).
- M4-02: `tests/m4/differential_test.sh` compares evaluator vs `langc run` on the same 9-file corpus, values/recursion/control flow/traps.
- M4-03: `src/ssa/ssa.cpp` rejects undefined phi inputs, intra-block use-before-def, entry/branch/value bounds, dominance and phi-predecessor errors (probed against the built lib).
- M4-04: explicit `-pie` at `src/driver/main.cpp:308-310`; generated binaries are `Type: DYN (Position-Independent Executable file)`.
- M4-05: wrapper is `int main(int argc, char** argv)` (`src/driver/main.cpp:270-278`).
- M4-06: `src/driver/main.cpp:132-137` runs `checkBorrowing`/`checkDrops` after init verification and before SSA; both reject non-Copy/unknown MIR.
- M4-07: e2e runs real timeout (124 + E0801 on `tests/m4/timeout.lang`), unary/negative execution (251), and readelf PIE on generated exe.
- Extra semantics probed: division/remainder truncate toward zero with dividend sign (`-7/2` → -3, `-7%2` → -1, `7%-2` → 1), INT_MIN/-1 traps, div-by-zero and overflow traps, bool phi, nested never-branch, default `a.out`/`a.ll` emit all correct.

Not independently re-run: the 9 configuration matrix and sanitizer e2e (only debug rebuilt); those counts rest on `reports/m4/logs/`, spot-checked for consistency.
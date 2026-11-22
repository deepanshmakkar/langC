MILESTONE: M9
VERDICT: NEEDS_CHANGES
CRITICAL: 3  MAJOR: 1  MINOR: 3

Method: verified the frozen diff hash, read the full diff and changed code, and ran targeted probes with `build/debug/langc` built from the frozen sources. No repository files were modified. I did not rerun the full nine-config ctest matrix; the evidence tables were inspected directly.

Hash check:

```text
sha256sum reports/m9/M9.diff
72ae01ef281103799140fc746f7e3ee4a3cb0269610c8cfd933b3ed8f4004ec0
```

This matches `reports/m9/M9.diff.sha256`; the regenerated diff against base `efcb244` is identical.

---

## F1 — CRITICAL — SCCP does not terminate on phi of parameter and constant

**File:** `src/ssa/opt.cpp:545`, `src/ssa/opt.cpp:547-572`, `src/ssa/opt.cpp:627-629`

**Spec:** `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:310` (SCCP lattice and executable-edge tracking; must converge), `:280` (preserve traps).

The SCCP lattice is initialized all-zero at `opt.cpp:545`, and parameters are never initialized:

```cpp
std::vector<Lattice> lattice(function.values.size());   // 545
```

The phi merge at `opt.cpp:556-566` is non-monotone:

```cpp
Lattice merged = candidate;                              // 556
...
} else if (current.state != 1) {                         // 564
    merged = candidate;                                  // 565
}                                                        // 566
```

An incoming `Unknown` demotes an existing `Constant` back to `Unknown`; the next constant incoming restores `Constant`, so `changed` remains true forever. Instructions with unknown operands also stay `Unknown` (`opt.cpp:627-629`), so this is not limited to one phi shape.

**Probe:** valid program

```lang
fn pick(a: i32) -> i32 { if a < 3 { a } else { 0 } }
fn main() -> i32 { return pick(5); }
```

`--opt=O0` builds successfully (exit 0). `timeout 10 build/debug/langc build test.lang --emit=llvm-ir --opt=O1 --dump-passes -o test.ll` exits **124**; no output is produced.

**Required correction:** initialize parameters and any non-instruction inputs to `Overdefined`, then implement a monotone join: `Overdefined` is top, `Unknown` is bottom, equal constants stay constant, differing constants become `Overdefined`. Merely changing `opt.cpp:564` so a `Constant` is never demoted would make `phi[param, const]` fold to the constant and become unsound.

**Acceptance:** the `pick` program compiles at O1, terminates, and does not fold the parameter branch; a unit test covers `phi[param, const]`, `phi[param, param]`, and `phi[const, const]` with a timeout.

---

## F2 — CRITICAL — DCE deletes trap-capable instructions whose results are unused

**File:** `src/ssa/opt.cpp:734-824` (roots at `:743-762`, deletion at `:813-819`); `src/ssa/opt.cpp:463-471` (neg(neg) combine), `:522-527` (x*0)

**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:207` (“`trap` is observable and cannot be removed or moved if that changes whether/when a program traps”), `:281` (DCE removes only unused pure **non-trapping** instructions; preserves MayTrap), `:311` (DCE roots must include traps/may-trap instructions), `:37` (every instruction has a may-trap bit).

DCE roots only calls, terminator values, and branch conditions. It deletes every other instruction with a destination that is not live, including `Div`, `Rem`, checked `Add`/`Sub`/`Mul`, and `Neg`. There is no may-trap predicate or instruction bit anywhere in the SSA record.

`instructionCombine` makes this worse for `neg(neg x)`: it erases the outer neg and aliases its result to the inner neg’s operand (`opt.cpp:463-471`). If DCE then removes the now-dead inner neg, both the operation and its INT_MIN trap disappear. The comment at `:464-465` (“the inner neg’s trap ... has already executed”) is false once DCE can delete the inner neg.

**Probes** (O0 build/run vs O1 build/run; all source accepted):

| Program | O0 | O1 |
|---|---:|---:|
| `let z: i32 = 1 / 0; return 0;` | 0 / 132 | 0 / 0 |
| `let z: i32 = 2147483647 + 1; return 0;` | 0 / 132 | 0 / 0 |
| `let x: i32 = -2147483648; let y = -(-x); return 0;` | 0 / 132 | 0 / 0 |
| `let x: i32 = -2147483648; return -(-x);` | 0 / 132 | 0 / 0 |
| `fn f(x: i32) -> i32 { return -(-x); }` called with INT_MIN | 0 / 132 | 0 / 0 |
| `let a: i32 = 1 / 0; return a * 0;` | 0 / 132 | 0 / 0 |
| `let a: i32 = 1 / 0; return a + 0;` | 0 / 132 | 0 / 132 |

O1 LLVM for `f` is `define i32 @langc_fn_f(i32 %v0) { entry: ret i32 %v0 }`; O0 emits two `call i32 @langc_rt_neg_i32`. This is an observable semantic change, not a performance optimization.

**Required correction:** add a may-trap predicate/bit and root all potentially trapping instructions in DCE, or prove non-trapping before deletion. Do not combine `neg(neg)` unless the inner trap is preserved. Update the implementation-summary claim that traps are preserved.

**Acceptance:** all seven probes produce the same trap status at O0 and O1; a unit test with a dead trapping instruction and a live `neg(neg)` INT_MIN case passes after full DCE.

---

## F3 — CRITICAL — DCE deletes phi incoming definitions, leaving dangling phi operands

**File:** `src/ssa/opt.cpp:734-824` (phi marking at `:767-793`, deletion at `:813-819`); `src/ssa/ssa.cpp:307-318`

**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:309` (repair edge-indexed phi inputs), `:311` (DCE must preserve valid SSA roots).

DCE never removes a phi, and it marks a phi’s incoming values live only when the phi destination itself is live. A dead phi therefore remains while its incoming instruction definitions are deleted. Post-DCE verification then fails.

**Probe:**

```lang
fn f(c: bool) -> i32 {
    let x: i32 = if c { 1 + 2 } else { 3 + 4 };
    return 0;
}
fn main() -> i32 { return f(true); }
```

O0 builds and runs (exit 0). O1 fails with exit 3:

```text
;; failed after dce
...
%v7 = phi i32 [bb1: %v6] [bb2: %v3]
%v8 = const.i32 0
return %v8
langc: internal error: SSA use of undefined value
```

`%v6` and `%v3` were deleted; the phi still references them.

**Required correction:** either mark every phi incoming definition live (conservative, minimal), or delete dead phis and their incoming entries during DCE. Ensure the verifier is re-run after DCE.

**Acceptance:** the dead-phi program compiles at O1 without an internal error; a unit test with a dead phi whose incoming values are instructions passes.

---

## F4 — MAJOR — Tests and differential evidence deliberately avoid the failing cases

**File:** `tests/unit/ssa_opt_test.cpp:236`, `tests/m9/opt_differential.sh:9-29`, `reports/m9/checks.tsv:43`, `reports/m9/opt_vs_baseline.tsv`, `reports/m9/M9_IMPLEMENTATION.md:39,42-45`

**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:347` requires conformance fixtures for optimized-vs-unoptimized behavior, trap edges, and pass invalidation.

The unit test explicitly avoids the DCE failure:

```cpp
// Keep the trap-capable results live so DCE does not remove the lines under test.
call(kNoValue, "consume", {6, 7, 8, 9, 11, 12, 13});
```

(`tests/unit/ssa_opt_test.cpp:236`)

The differential script only iterates `tests/m4/corpus/*.lang` and compares exit statuses, with no timeout (`tests/m9/opt_differential.sh:9-29`). All M4 trap cases use the trapping result (`divzero`: `return 1/0`; `overflow`: returned; `unary_min_trap`: returned), so status equality never tests a dead trap. Consequently 88/88 checks and 20 tests × 9 configs pass while F1–F3 fail.

The implementation summary claims DCE “keeps calls/terminators/phi inputs” (`M9_IMPLEMENTATION.md:39`) and that folding “never removes a potential trap” (`:42-45`); both are false for dead values. `reports/m9/opt_vs_baseline.tsv` is internally consistent, but it does not prove the stated semantics.

**Required correction:** add adversarial fixtures: dead trap, dead overflow, double-neg INT_MIN with dead/live result, phi[param,const], dead phi, same-target branch, and a timeout around every compile. Change the trap test so DCE sees a dead trap and asserts it remains.

**Acceptance:** new tests fail on the current implementation and pass after F1–F3; the full nine-config matrix remains green; the evidence table includes the new cases.

---

## F5 — MINOR — Same-target branch can erase both phi incoming entries; SCCP leaves stale targets

**File:** `src/ssa/opt.cpp:354-365`, `:431`, `:659-670`; `src/ssa/ssa.cpp:307-318`

**Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:309`.

`dropPhiIncoming` removes every incoming whose predecessor ID matches. If a branch has the same target for both arms, folding it to a jump leaves one predecessor edge but two phi entries were erased, producing a phi predecessor-count mismatch. The current frontend does not appear to emit same-target branches, so this is latent, but the verifier accepts such IR and `dropPhiIncoming` is not edge-aware.

Separately, SCCP’s branch fold (`opt.cpp:659-670`) sets `kind=Jump`, `target`, and `condition=kNoValue` but does not clear `true_target`/`false_target`; `constantFold` does clear them (`:435-436`). This is currently cosmetic because the printer/verifier ignore those fields after the kind change.

**Required correction:** either reject same-target branches in the verifier/builder or make phi-edge removal account for the specific edge; clear inactive terminator fields in SCCP.

**Acceptance:** a unit test constructing a same-target branch with a phi produces valid IR or a clean rejection, never an ICE; dumps do not show stale targets.

---

## F6 — MINOR — `src/ssa/opt.cpp` is listed twice in CMake

**File:** `CMakeLists.txt:139` and `CMakeLists.txt:141`

Both lines list `src/ssa/opt.cpp` in `add_library(langc_ssa STATIC ...)`. The build still succeeds, but the file is compiled twice and the target definition is unclean.

**Correction:** remove the duplicate at `:141`.

**Acceptance:** one occurrence; clean configure/build; no duplicate object in the archive.

---

## F7 — MINOR — Global clang-tidy suppression weakens the quality gate

**File:** `.clang-tidy:6`, `src/driver/main.cpp:137`

`.clang-tidy` globally adds `-bugprone-easily-swappable-parameters`, and `main.cpp:137` retains a now-redundant `// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)`. This is a repository-wide weakening of an existing check rather than a local fix.

**Correction:** remove the global suppression; use a targeted `NOLINT` or restructure the relevant signature; remove the redundant local suppression if the check is re-enabled.

**Acceptance:** clang-tidy passes with the check enabled and no new global suppression.

---

## What checked out

- The frozen diff hash and regenerated diff match; base is `efcb244`.
- The per-stage framework is genuinely load-bearing: `optimize()` re-verifies after every pass (`opt.cpp:1089-1101`), dumps the failing stage, and the final verify at `:1118-1120` caught F3. Timing (`:1083-1123`), dumps (`:1113-1116`), and the O0 no-mutation path (`:1060-1066`) are real, not decorative.
- GVN is dominance-scoped (`opt.cpp:826-901`, check at `:887`), skips calls, and no unsound merge was found; the sibling-block unit test is meaningful.
- Block IDs are kept equal to indices by `compactBlocks` (`opt.cpp:190-232`) and the pipeline preserves the invariant, so DCE/GVN indexing is safe under the current pass order.
- `checkedBinary` (`opt.cpp:289-313`) correctly rejects divide-by-zero and `INT32_MIN / -1`; constant folding itself keeps trapping operations. The trap loss is DCE, not the arithmetic folder.
- The diff is scoped to SSA optimization, the driver, tests, and reports; it does not expand M8’s typed IR or the frontend, and it matches `SCOPE.md:413` §9.2.
- O0 makes no SSA mutation; no undisclosed O0 behavior change was found in the diff. The `ssa.cpp` verifier change uses locally recomputed predecessors and is a robustness improvement for valid IR.

No owner decision or spec conflict is involved: the spec is explicit that traps are observable and that DCE must preserve may-trap instructions. These are ordinary implementation defects. The working tree must not be accepted or committed as M9 until F1–F3 are fixed and F4’s coverage gap is closed; then a fresh reviewer should inspect the new diff.
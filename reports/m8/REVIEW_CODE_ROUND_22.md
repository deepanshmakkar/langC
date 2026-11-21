**VERDICT: NEEDS_CHANGES**

## M8-R22-1 — MAJOR — same-block use-before-definition is not enforced for `sret`/`environment`

**Where**
- `src/ssa/typed.cpp:1752-1758` — the new loop validates `inst.sret` and `inst.environment`, but at `src/ssa/typed.cpp:1756` it passes `std::numeric_limits<std::size_t>::max()` as the use order:
  `require_operand(extra, block.id, std::numeric_limits<std::size_t>::max(), true);`
- That disables `src/ssa/typed.cpp:687-689`:
  `if (definition_block[value] == block && definition_order[value] >= order) fail("SSA use before definition in block");`
- The check is in the opcode-specific loop `src/ssa/typed.cpp:1336-1337`, which iterates `for (const Instruction& inst : block.instructions)` without an index, so no instruction order was available and `max` was used. The first loop already has `const std::size_t order = block.phis.size() + index + 1` at `src/ssa/typed.cpp:760`.

`max` is correct for phi operands (`src/ssa/typed.cpp:755`) and terminators (`:835`, `:839`, `:861-862`), because those execute after all instructions. It is wrong for an instruction field that is consumed at that instruction.

**Spec**
- `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:32` — “A use must be dominated by its definition.”
- `:29` — every non-constant SSA value has one defining instruction and one canonical type.
- `:347` — invalid verifier states must have fixtures.
- `reports/m8/FIXES_CODE_ROUND_22.md` claims the new checks enforce “range, definition, dominance, use-before-definition”.

**Reproduction** (synthetic IR; built against the frozen `build/debug` libraries, run rc 0)
1. One-block function; `CallDirect`, result type `aggregate("Agg",{i32})`, `callee="callee"`, conservative effects, `call.sret = value(fn, nullptr)`; then a `StackAddr` defining that same `ValueId` as `ptr<Agg>` at instruction index 1; `Ret`. `verify(fn)` → `ACCEPT`. Adding the callee function to a `Program` and calling `verify(program)` → `ACCEPT`.
2. One-block function; `CallDirect` of type `unit`, `call.environment = value(fn, i32)`; an `Iconst` defining that value after the call; `Ret`. `verify(fn)` → `ACCEPT`.
3. Contrast: the same sret/environment definition in a non-dominating block rejects `"SSA value used outside its dominator (0 def 1 use 0)"`; an undefined sret rejects `"SSA use of undefined value"`. Only the same-block order is missing.

**Correction**
Thread the instruction order into this check. Either index the opcode loop at `src/ssa/typed.cpp:1337` and pass `block.phis.size() + index + 1`, or move the sret/environment loop into the indexed first loop’s call branch at `src/ssa/typed.cpp:764-783`, where `order` is already available at `:760`. Do not change the legitimate `max` uses for phis/terminators.

**Acceptance**
- Add fixtures where the call is instruction 0 and the `sret`/`environment` definition is instruction 1; `verify(Function)` and `verify(Program)` must throw `"SSA use before definition in block"` with no signal.
- The fixture must go red if `order` is replaced by `max`.
- A valid sret/environment defined before the call still passes; existing suite and 9-config gate remain green.

## M8-R22-2 — MINOR — expected types still unchecked in `verify(Function)`

**Where**
- `src/ssa/typed.cpp:1756-1757` — sret/environment are only tested for definition and non-null type, not for the expected pointee/call-result type.
- `src/ssa/typed.cpp:861-863` — the indirect-noreturn callee is only tested for definition and non-null type, not for `pointer -> function returning never`.

**Spec**
- `03_IR...:137` — calls take a callee/signature plus exactly typed arguments; aggregate results go through hidden `sret`.
- `:180` — `call.noreturn.*` has a callee value; `sret_dest` and `environment_pointer` are hidden operands.
- `:231` — invalid call `sret`/environment metadata must be diagnosed.
- Round-21 correction (`reports/m8/REVIEW_CODE_ROUND_21.md`): treat these as real uses with “expected type (function pointer -> never; sret pointer to the call result type)”.

**Reproduction**
- `sret = i32` on an aggregate-returning call: `verify(fn)` → `ACCEPT`.
- Indirect-noreturn `terminator.callee = i32`: `verify(fn)` → `ACCEPT`.
- End-to-end mitigation: `verify(Program)` rejects these at `src/ssa/typed.cpp:2352-2356` (`"SSA call sret type mismatch"`) and `src/ssa/typed.cpp:2298-2305` (`"SSA noreturn indirect target is not a function"`), so no invalid `Program` escapes. The gap is the public `verify(Function)` entry and the fix report’s “canonical type” wording.

**Correction**
Add the local checks in `verify(Function)`: for sret require `Pointer` and `sameType(*sret.pointee, *inst.type)`; for the indirect-noreturn callee require a pointer to a `Function` with `Never` result (mirror the program-pass checks). Alternatively, explicitly document that type validation is program-level only and narrow the claim; add the missing fixtures either way.

**Acceptance**
Wrong-typed sret/callee fixtures must throw from `verify(Function)` without a signal; valid calls remain accepted.

## Round-21 finding status

- **M8-R21-1 crash is fixed:** undefined indirect-noreturn callee, undefined sret, and undefined environment now throw `"SSA use of undefined value"` from both `verify(Function)` and `verify(Program)`, rc 0, no signal. The two round-21 SIGSEGV probes no longer crash.
- **Range/definition/dominance are enforced:** non-dominating sret, environment and indirect-noreturn callee probes reject `"SSA value used outside its dominator (0 def 1 use 0)"`.
- **Load-bearing confirmed:** deleting the sret/environment loop (`src/ssa/typed.cpp:1752-1758`) aborts the suite with rc 134 and `no throw: undefined_sret (expected undefined value)` at `tests/unit/ssa_ir_test.cpp:108`; deleting the indirect-noreturn callee block (`src/ssa/typed.cpp:859-864`) aborts with `no throw: undefined_noreturn_callee`. Both match the claimed `-6`.
- **No remaining null-deref path found:** the unguarded program-pass dereferences at `src/ssa/typed.cpp:2311`, `:2333`, `:2367`, `:2373` rely on the `verify(Function)` invariant that every defined value has a non-null type. Results[0] is checked at `:1360-1362`; results[1] via `require_result(1, ...)` in every two-result case; parameters/phis via `type_of`; all 95 opcode cases exist and each result-shape group checks its count. `Prover::typeOf` at `src/ssa/provenance.cpp:177-179` is null-safe. Adding local guards would be cheap defence-in-depth, but there is no reachable null path after `verify(Function)`.
- **Not counted as a finding:** `environment` is still only range-checked in `verify(Program)` (`src/ssa/typed.cpp:2358-2361`), and any defined type passes `verify(Function)`; spec `:180` calls it an environment pointer, but the round-21 correction only required value-use validation.

## Evidence / scope

- Frozen diff verified: `reports/m8/M8.diff` sha256 `4c9db0e23085d927b98454124e05794aa8d7328ac0f1881d5ee73abca4cd43f7`, matching `reports/m8/M8.diff.sha256` and the regenerated worktree diff; base commit `36e4df34f662`.
- `reports/m8/checks.tsv`: 78 data rows, 78 PASS, 0 FAIL. `reports/m8/test_counts.tsv`: 9 configurations (`gcc-debug/release/asan/ubsan`, `clang-debug/release/asan/ubsan/asan-ubsan`) × 19/19.
- Timestamps: final sources 22:54, `build/debug/langc_ssa_ir_tests` 23:01, `checks.tsv` and logs 23:14, `M8.diff` 23:14:36 — evidence postdates the frozen sources. `reports/m8/logs/ctest-gcc-debug.log` reports 19/19; `./build/debug/langc_ssa_ir_tests` rc 0.
- Changed non-report files: `include/langc/ssa/provenance.h`, `include/langc/ssa/typed_ir.h`, `src/driver/main.cpp`, `src/ssa/provenance.cpp`, `src/ssa/typed.cpp`, `tests/unit/ssa_ir_test.cpp`, `CMakeLists.txt`. No `spec/`, `src/frontend`, `src/sema` or lexer changes; `SCOPE.md:511-524` authorizes M8.
- Probes/mutation copies were built under `/home/debianuser` (ephemeral; repository mounted read-only, no repository edits).

```text
MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: M8-R22-1 src/ssa/typed.cpp:1752-1758; M8-R22-2 src/ssa/typed.cpp:1756-1757, src/ssa/typed.cpp:861-863
EVIDENCE: reports/m8/M8.diff (+.sha256), reports/m8/CODE_REVIEW_REQUEST.md, reports/m8/REVIEW_CODE_ROUND_21.md, reports/m8/FIXES_CODE_ROUND_22.md, reports/m8/checks.tsv, reports/m8/test_counts.tsv, reports/m8/logs/ctest-gcc-debug.log
```

Skipped: full 9-config `run_checks.sh` rerun (it wipes `build/` and takes tens of minutes); used the saved logs, the built unit binary and direct probes. Risk: M8-R22-1 is unreachable from current `fromSsa` output, but `verify(Program)` is a public entry called from `src/driver/main.cpp:207`, so malformed/future IR can be accepted.
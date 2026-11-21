**VERDICT: NEEDS_CHANGES**

## M8-R21-1 — MAJOR — `verify(Program)` still null-derefs undefined `ValueId`s

**Where**
- `src/ssa/typed.cpp:2283` — `const Type& callee_type = *function.values[terminator.callee];` (only range-checked at `:2281-2282`).
- `src/ssa/typed.cpp:2337` — `const Type& sret = *function.values[inst.sret];` (only range-checked at `:2336`).

**Why it passes `verify(Function)`**
- The indirect `call.noreturn.*` callee is not in `terminator.arguments`; only arguments are `require_operand`-checked (`src/ssa/typed.cpp:838-840`). The noreturn block (`:854-860`) checks only the direct callee name and successor count.
- `inst.sret` is not in `inst.operands`; call validation (`src/ssa/typed.cpp:1743-1776`) never validates it. `sret` is checked only in `verify(Program)` at `:2331-2341`.
- A `Function::values` hole (`value(fn, nullptr)`, never defined) therefore survives the whole-function pass and reaches the first `*values[...]` deref in the program pass.

**Reproduction** (both verified against the frozen diff; synthetic IR built with the test-style helpers)
1. Unit function, `terminator.kind = TerminatorKind::CallNoreturnIndirect`, `terminator.callee = value(fn, nullptr)` (undefined), `Program{fn}`, `verify(program)` → SIGSEGV, rc 139. UBSan: `reference binding to null pointer of type 'element_type' (aka 'langc::typed_ssa::Type')` at `src/ssa/typed.cpp:2283:39`.
2. Callee returning `aggregate("Agg",{i32})`; caller has `CallDirect` with aggregate result, `inst.sret = value(caller, nullptr)` (undefined), conservative effects, `verify(program)` → SIGSEGV, rc 139. UBSan: same error at `src/ssa/typed.cpp:2337:44`.

**Spec**
- `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:29` — every non-constant SSA value has one defining instruction and one canonical type.
- `:31` — no undef/untyped integer exists in this IR.
- `:32` — a use must be dominated by its definition.
- `:347` — invalid verifier states must have fixtures.

**Correction**
Treat `terminator.callee` (indirect noreturn) and `inst.sret` as real value uses in `verify(Function)`: range, definition (non-null), and expected type (`function pointer -> never`; `sret` pointer to the call result type). Add null guards in `verify(Program)` at `:2283`/`:2337` as defence-in-depth. `inst.environment` (`:2343-2346`) is likewise only range-checked; validate it as a value use at the same time.

**Acceptance**
- Both probes throw `"SSA value has no type"` (or a dedicated diagnostic) with no signal.
- Negative fixtures added for undefined `sret` and undefined indirect-noreturn callee.
- Deleting either guard turns the suite red; all existing checks remain green.

## Round-20 findings — resolved
- **M8-R20-1:** `inherit` guard at `src/ssa/typed.cpp:1008` is effective. Probes for Select true arm, Select false arm, phi incoming, `FieldAddr`, `ElementAddr` and `PtrOffsetUnsafe` all throw `"SSA value has no type"` (rc 0). No other unguarded `values[...]` deref remains in the origin/provenance passes (`type_of` at `:591-594` and `Prover::typeOf` at `src/ssa/provenance.cpp:178` are null-safe).
- **M8-R20-2:** direct `verifyProvenance(fn, analyzeCfg(fn))` on null `inst.type` throws `"SSA instruction type is missing"`. Removing the guard block aborts the suite at `tests/unit/ssa_ir_test.cpp:3839` (`Assertion 'threw' failed`, rc 134).
- **Load-bearing:** deleting `src/ssa/typed.cpp:1008` makes the unit suite SIGSEGV (rc 139).

## Evidence / scope
- Frozen diff verified: `reports/m8/M8.diff` sha256 `95a97938b00daacdf7aaa876ad9434cd14d363ad3a2839107a00801260cb2554`, matching `.sha256` and the worktree diff.
- `reports/m8/checks.tsv`: 78 data rows, 78 PASS, 0 FAIL. `reports/m8/test_counts.tsv`: 9 configurations × 19/19.
- Independent unit run: `./build/debug/langc_ssa_ir_tests` rc 0. `ctest` could not be rerun because the review workspace is read-only (`build/debug/Testing/Temporary/LastTest.log` cannot be written); saved ctest logs show 19/19 for all configurations.
- Scope clean: no spec/frontend/sema/lexer changes; `SCOPE.md:511-524` authorizes only the typed-SSA engine/verifier; `reports/m8/OWNER_DECISION_EXTENTS.md` option 3 is documented and its invariants are implemented (unknown/foreign origins accepted unchecked, ambiguous origins rejected).

```text
MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 0
FINDINGS: M8-R21-1 src/ssa/typed.cpp:2283, src/ssa/typed.cpp:2337
EVIDENCE: reports/m8/M8.diff (+.sha256), reports/m8/checks.tsv, reports/m8/test_counts.tsv, reports/m8/REVIEW_CODE_ROUND_20.md, reports/m8/FIXES_CODE_ROUND_21.md, reports/m8/OWNER_DECISION_EXTENTS.md, SCOPE.md:511-524; probes in /home/debianuser/probes/m8r21 (ephemeral, reproduce as above)
```

Skipped: full 9-config ctest rerun (read-only workspace); used the saved logs plus the unit binary and direct compiler probes. Risk: the two crashes are unreachable from current `fromSsa` output (it types every value and emits no `sret`/noreturn terminator), but `verify(Program)` is a public verifier entry called from `src/driver/main.cpp:207`, so malformed or future IR can still take it down.
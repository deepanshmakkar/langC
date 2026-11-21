**Verdict: NEEDS_CHANGES** — the round-20 fixes for both R19 findings are real, but the null-type class is only half closed: `inherit` still dereferences a null *value* type and crashes the verifier.

## M8-R20-1 — MAJOR: null `Function::values[]` entry crashes `verify()` at `src/ssa/typed.cpp:1008`

```cpp
} else if (from < function.values.size()) {
    const Type& type = *function.values[from];   // typed.cpp:1008
    if (type.kind == Type::Kind::Pointer || type.kind == Type::Kind::FatRef) {
```

`inherit` trusts `function.values[from]`, but the round-20 pre-scan (`src/ssa/typed.cpp:579-584`) checks only `inst.type`. A value can have a valid defining `Instruction::type` while its `values[]` entry is null (the fixture API itself builds this at `tests/unit/ssa_ir_test.cpp:3792`, `value(fn, nullptr)`). Reachable from Select arms (`typed.cpp:1123-1124`), PtrOffsetUnsafe/FieldAddr/ElementAddr operand 0, and phi incoming (where it's effectively dead).

- **Spec:** `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:29` (every SSA value has one canonical type), `:61`/`:108`/`:120` (select/element operand typing), `:347` (invalid verifier states must be fixtures).
- **Repro (one bash call; /home/debianuser is ephemeral):** build a Function with params `bool`, `ptr<i32>`; `bad = value(fn, nullptr)`; `Nullconst` with valid `inst.type=ptr<i32>` defining `bad`; `Select` `{bool, base, bad}`. `verify(fn)` → plain build **SIGSEGV rc=139**; UBSan: `runtime error: reference binding to null pointer of type 'element_type' (aka 'langc::typed_ssa::Type')`, frame `langc::typed_ssa::verify(...)::$_7::operator()` **src/ssa/typed.cpp:1008:36`, caller **src/ssa/typed.cpp:1123:25**. `verifyProvenance(fn, analyzeCfg(fn))` accepts it (safe there), so only the typed entry point crashes.
- **Correction:** before the deref, `require(function.values[from] != nullptr, "SSA value has no type")` (reuse the existing diagnostic from `type_of`, `typed.cpp:591-594`); or null-check and skip as unknown provenance — rejection is the consistent choice.
- **Acceptance:** hand-built select probe throws `SSA value has no type` (no SIGSEGV), ASan/UBSan clean, fixture added; mutation deleting the check reddens the suite.

## M8-R20-2 — MINOR: provenance missing-type guard has no regression test (`src/ssa/provenance.cpp:1114-1120`)

The guard is correct (direct probe throws `SSA instruction type is missing`), but no test calls `verifyProvenance` directly (`include/langc/ssa/provenance.h:22`; only caller is `typed.cpp:2038`). Mutation M4 (delete the guard loop, 433 bytes) leaves all 19 tests green. The round-20 claim "verifyProvenance repeats the same guard" is therefore behaviorally true but unpinned.
- **Spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:347` (fixtures for invalid verifier states).
- **Correction:** add a fixture calling `verifyProvenance(fn, analyzeCfg(fn))` on a null-`inst.type` instruction expecting `SSA instruction type is missing`.
- **Acceptance:** deleting the guard makes that fixture fail.

## Verified fixed / clean (no findings)

- **M8-R19-1 (instruction type):** null-type StackAddr/ElementAddr/FatrefStore probes all throw `SSA instruction type is missing` in both `verify()` and `verifyProvenance`; no crash. Mutation deleting the typed pre-scan → SIGSEGV rc=139, so it is load-bearing.
- **M8-R19-2 (merge order):** known-stack/global + unknown (param, reinterpret) select accepted unchecked in both arm orders (claims 1 and 99); known/known differing offsets and two allocations → `SSA element address origin is ambiguous` in both orders; known + dynamic offset → `SSA element address offset is not statically known` in both orders. Deleting the offset comparison → `no throw: select_known_offsets`; deleting Unknown adoption → `no throw: unknown_then_two_stack_origins`.
- **Extents/trust boundary:** stack/global object-size extents and carrier pairing behave as specified; unknown provenance is never promoted (extent skip is double-guarded at `typed.cpp:1252-1259`, so neutralizing only the first branch is a no-op — not a fixture gap).
- **Scope:** no `spec/`, frontend, sema, lexer or parser files in `M8.diff`; SCOPE.md:511-524 gate respected; owner option-3 boundary documented and unviolated.
- **Evidence:** `M8.diff` sha256 `306486a6…d4968` matches; worktree == diff byte-for-byte (all 100 paths); no unstaged/untracked changes; `git diff --check` and clang-format clean; 78/78 PASS rows; 9 × 19/19; debug/ubsan/asan-ubsan unit binaries rc=0. Log mtimes are all `22:17:02` (filesystem re-materialization, not a real run order) and `build/debug` was rebuilt at `22:17:21` after checks — content and independent builds still pass, so noted but not counted as a finding.

```text
MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: M8-R20-1 src/ssa/typed.cpp:1008; M8-R20-2 src/ssa/provenance.cpp:1114
EVIDENCE: reports/m8/M8.diff, reports/m8/M8.diff.sha256, reports/m8/checks.tsv,
          reports/m8/test_counts.tsv, reports/m8/logs/, reports/m8/REVIEW_CODE_ROUND_19.md,
          reports/m8/FIXES_CODE_ROUND_20.md
```

Skipped: full `run_checks.sh` for all 9 configs (tens of minutes) — used saved logs plus direct runs of the three built unit binaries; risk: the late `build/debug` rebuild means I did not re-proof the exact artifact under `checks.tsv`, though it re-verifies for the frozen sources. No repository files were modified.
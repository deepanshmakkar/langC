I'll start by reading the key documents and verifying the diff identity.Diff hash matches. Now verifying that M8.diff is actually the diff of the staged code tree.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 3  MAJOR: 8  MINOR: 3

**Critical**

- **M8-R3-01** `src/ssa/typed.cpp:1888-1891` — source remainder emits `SremChecked` but creates no guard/trap. Probe `fn main() -> i32 { 7 % 3 }` with `build/asan/langc check` exits 3: `langc: internal error: SSA checked instruction has no guard`. R2-05’s “real guard” claim is false.
- **M8-R3-02** `src/ssa/typed.cpp:1317-1333` — `FatrefStore` `const_cast`s the carrier and mutates `descriptor_initialized` inside `verify(const Function&)`. State is a single global flag, not path/join sensitive. A store on one branch followed by a load on a sibling branch is accepted; probe: `descriptor sibling-path load: ACCEPTED (BUG)`. Related dead logic at `:880-931` (`carrier_data_defined` is unused).
- **M8-R3-03** `src/ssa/typed.cpp:1727-1747`, `:1837-1848` — source add/sub/mul and unary negation are projected as wrapping opcodes (`IaddWrap`/`IsubWrap`/`ImulWrap`, zero+`IsubWrap`), dropping the mandatory traps in `SCOPE.md:131,175`. Division/signed overflow at `:1862-1887` also always uses `DivisionByZero` for the overflow trap. Typed IR is not yet executed, but this violates the required source→SSA projection semantics.

**Major**

- **M8-R3-04** `src/ssa/typed.cpp:1371-1462` — `constructSsa` rewrites every use of every old definition to each inserted phi destination. With multiple phis the last wins globally; a diamond phi rewrites its own incoming to itself. No test calls `constructSsa`.
- **M8-R3-05** `src/ssa/typed.cpp:1698-1705` — `destroyPhi` emits wrong parallel copies for cycles. For `a←b, b←a` it yields `b = old b`; the test at `tests/unit/ssa_ir_test.cpp:354-367` only checks count/temp presence, not semantics.
- **M8-R3-06** `src/ssa/typed.cpp:979-989` — `InegChecked` is grouped as binary; the spec’s unary form is rejected (`SSA checked arithmetic malformed`) while an invalid two-operand form is accepted.
- **M8-R3-07** `src/ssa/typed.cpp:1115-1121`, `:1142-1147` — `IntToPtrUnsafe` accepts 32-bit integers (spec requires `usize`); `Fpext`/`Fptrunc` do not enforce width direction, and same-width conversions are accepted.
- **M8-R3-08** `src/ssa/typed.cpp:785-792`, `:1475-1590` — `CallNoreturnDirect`/`Indirect` have no callee lookup, signature, arity, or argument checks. Probe: `noreturn unknown callee: ACCEPTED (BUG)`.
- **M8-R3-09** `src/ssa/typed.cpp:682-696`, `:794-830` — `valid_bool` is rejected as a normal instruction operand/condition, but can flow through phi incoming values and terminator arguments. Probe: `valid_bool phi: ACCEPTED (BUG)`.
- **M8-R3-10** `src/ssa/typed.cpp:1178-1205`, `:1283-1293`, `:1308-1316`, `:1345-1360` — shape contracts remain weak: `FieldAddr` allows non-aggregate pointees and arbitrary fields; aggregate/enum writers check only result counts; `FatrefLoad` does not check carrier element/mutability pairing; `SliceFromArray`/`StringLiteral` only require two operands.
- **M8-R3-11** `src/ssa/typed.cpp:1610` — `renameValues` returns metadata only; source-variable SSA renaming/use rewriting is not implemented. The report admits this, but M8’s construction story remains incomplete.

**Minor**

- **M8-R3-12** `tests/unit/ssa_ir_test.cpp:465-587` — the aggregate/address “bad” test still throws earlier on `Sext i32→i32`, `Trunc`, or `IntToPtr u32`; changing `CharIcmp` to `Oeq` does not isolate the char-predicate rule.
- **M8-R3-13** `tests/unit/ssa_ir_test.cpp:354-367`, `:398-426`, `:598-647` — no semantic `destroyPhi` test, no `constructSsa` test, no fatref store/join test, and no source remainder/negation/cast/unit-call pipeline coverage.
- **M8-R3-14** `reports/m8/M8_IMPLEMENTATION.md`, `reports/m8/FIXES_ROUND_2.md` — overstatement: “17 test groups” vs actual 18; R2-05 remainder claim; descriptor pairing/`constructSsa`/`destroyPhi` presented as handled when they are not.

**Verified fixed**

R2-01 (unit-returning source call no ASAN crash), R2-02 (cross-component unreachable dominance rejected), R2-03 (`slice.element.addr` carrier/type/proof checks), R2-08 (phi liveness), R2-09 (conservative call effects), R2-11 (duplicate edges), R2-12 (intrinsic collision; `__langc_sdiv` source name passes), R2-15 (proof/guard canonicality), R2-17 (unsafe effects), R2-18 (evidence freshness). R2-04/06/10/13 are only partial; R2-05/07/16 remain unfixed.

**Evidence**

- `reports/m8/M8.diff` sha256 `43f277b074c48ba5057a5c1ec8c347cf72683a11d3810f90acc9ea639b78a39f` — matches. The staged tree equals `M8.diff` plus `reports/m8/diff.sha256`; no other delta. No unstaged changes.
- `reports/m8/run_checks.out`, `reports/m8/checks.tsv` — 78 checks, 0 failures; `reports/m8/test_counts.tsv` — 9 configurations × 19 tests pass. Direct `ctest --preset release` could not write its log because the build tree is read-only; the saved ctest logs show 19/19.
- `./build/release/langc_ssa_ir_tests` and `./build/asan/langc_ssa_ir_tests` both exit 0.
- `src/driver/main.cpp:203-207` confirms the source→SSA pipeline is wired to project-owned `typed_ssa::fromSsa`/`verify`; no parallel implementation.
- Probes were compiled under `/dev/shm`; no repository files were modified. No owner-only decision was encountered.
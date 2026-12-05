# M17 — Source-level loops, mutable bindings, logical operators (closure of M17)

Date: 2026-12-02 … 2026-12-05. Base commit: `80a3a6516c0760e34ecaec89986277298377d55b`.

## Authorization

- Owner decision `m00224`: option B of `reports/m17/OWNER_BLOCKER.md`.
- Recorded as `SCOPE.md` §12 "M17 owner decision" and `research/DECISION_LOG.md` D18.
- Boundary: `while`/`break`/`continue`, `let mut` + assignment, C-style `for`, short-circuit
  `&&`/`||`, block-like statements without `;`. Not authorized and not implemented:
  `!` on `bool`, `loop`, `match`, `var`, structs, enums, aggregates, traits, generics,
  closures, ownership/borrowing expansion.

## Defects fixed (all at HEAD before this milestone)

| ID | Defect | Fix |
|----|--------|-----|
| F1 | Block-like expression statement followed by another statement failed with `E0101 expected ';' or '}'` | `parser.cpp`: block-like expressions are accepted as statements without `;` |
| F2 | `continue;` was rejected by the statement parser although HIR/MIR already supported it | `parser.cpp`: `continue` parses to `Stmt::Kind::Continue` |
| F3 | `for` was desugared to `{init; while cond { body; step }}`, so `continue` skipped the step clause | `for` is now a first-class AST/HIR node (`Expr::Kind::For`, `HirExpr::Kind::For`) lowered to header/body/latch/exit MIR blocks with `loop_stack_` continuation = latch |
| F4 | Loop-local `let` re-initialisation reported `E0409 cannot assign to immutable binding` on the loop back edge | `MirInst::declaration` marks `let` initialisation; `requireWrite` skips a declaration write whose local is still possibly-uninitialized |
| F5 | Diagnostics named locals `#N` instead of the binding | `HirStmt::name` is carried into `MirLocal::name` (only when non-empty, so parameter names survive) |
| F6 | M2 gates failed: `tests/golden/negative/logical.lang` asserted `E0701` for `&&`, which is now legal | negative golden removed; `E0701` coverage moves to `struct_decl.lang`; stale `unsupported_while.lang`/`let_mut.lang` renamed to `unsupported_loop.lang`/`var_binding.lang` |
| F7 | `break`/`continue` outside a loop reached MIR and aborted with `internal error: continue outside loop` | `analyzer.cpp` tracks `loop_depth_` and reports `E0503` |
| F8 | `langc fmt` emitted `letmut` for `let mut`, producing unparsable output | `formatter.cpp` `wordLike` covers the whole keyword range |
| F9 | Initialization fixpoint did not terminate for a block that kills and re-initialises a local across a loop back edge (infinite worklist, hung `langc`) | `ownership.cpp` `solve()` detects a repeated block state and widens to the union of the states seen, treating a local any state shows initialized as initialized |

## Behavioral coverage

`tests/parity/m17/` (cross-backend, LLVM vs native, exit code + stdout + stderr):

| Fixture | Behavior | Result |
|---|---|---|
| `while_sum.lang` | `while` + `let mut` accumulator | 45 |
| `for_sum.lang` | C-style `for`, mutable counter | 45 |
| `for_control.lang` | `continue` runs the step clause, `break` skips it | 42 |
| `loop_control.lang` | `continue` + `break` inside `while` | 49 |
| `nested_loops.lang` | `for` containing `while` | 66 |
| `loop_carried.lang` | loop-carried mutable state (fib) with immutable loop-local `let` | 55 |
| `logical_short_circuit.lang` | `&&`/`||` short-circuit (right operand traps if evaluated) | 46 |

Negative coverage: `struct_decl.lang` (`E0701`), `unsupported_loop.lang` (`loop`, `E0701`),
`var_binding.lang` (`var`, `E0701`), `break_outside_loop.lang` and `continue_outside_loop.lang`
(`E0503`), plus the inline `struct` check in `tests/m2/frontend_contract_test.sh`.
`E0409` for assignment to an immutable binding is covered by the sema/ownership unit suites
and was verified by probe (`.tmp/m17verify/immutable_assign.lang`).

The parity harness now honours a `<fixture>.expected` file: the observed exit code must equal it
and the run must be diagnostic-free, so the positive corpus proves acceptance rather than mere
backend agreement. All seven M17 fixtures carry `.expected` files.

CTest registration: `langc_m17_parity` (`CMakeLists.txt`).

## Gates

`/tmp` is read-only in this environment, so all builds live under `build/`.

| Config | Configure | Build | Tests | Log |
|---|---|---|---|---|
| Clang Debug | 0 | 0 | 36/36 (846.38 s) | `final2-ctest-debug.log` |
| Clang Release | 0 | 0 | 36/36 (215.65 s) | `final2-ctest-release.log` |
| Clang Debug + ASan | 0 | 0 | 36/36 (1139.62 s) | `final2-ctest-asan.log` |
| Clang Debug + UBSan | 0 | 0 | 36/36 (2309.87 s, `--timeout 4000`; the 1500 s default is exceeded by sanitizer slowdown) | `final2-ctest-ubsan.log` |
| Clang Debug + ASan + UBSan | 0 | 0 | 35/35 excluding `langc_check_contract` (87.37 s) plus the contract script run directly (rc=0) | `final2-ctest-asan-ubsan-rest.log`, `final2-check-contract-asan-ubsan.log` |
| GCC 14.2 Debug | 0 | 0 | 36/36 (725.20 s) | `final2-ctest-gcc.log` |

All six configurations were re-run after the round-1 review fixes; the numbers above are the
post-fix runs. Build logs: `reports/m17/final2-build-<config>.log`.

Notes:
- The GCC config is Debug, matching the established M15 gate (`reports/m15/final-configure-gcc.log`).
  GCC 14 Release fails to build on a pre-existing test file, `tests/unit/native_call_test.cpp:80`
  (`add.results = {next};`), through a `-Werror=array-bounds` false positive in libstdc++'s
  `std::vector::operator=(initializer_list)`. This is unrelated to M17 and predates it.
- For ASan+UBSan the host aborted the CTest process inside the time budget the harness allows
  per command (the default 1500 s CTest timeout is far below ASan+UBSan runtime). The suite was
  therefore run as `ctest -E '^langc_check_contract$'` (35/35) plus the contract script itself
  (`tests/m2/frontend_contract_test.sh build/asan-ubsan/langc`, rc=0). No test was skipped.

## Scope amendment

`SCOPE.md` §12 "M17 owner decision — M17 closure" and `research/DECISION_LOG.md` D18.

## Deferred / out of scope (recorded, not implemented)

- Unary `!` on `bool` is still `E0701 unsupported unary operator`; `logical_short_circuit.lang`
  works around it with `x == false`.
- `loop` expressions, `match`, `var`, structs, enums and all later roadmap features remain rejected.
- The ownership initialization analysis stays a may-analysis; the cycle widening is optimistic
  about initialisation (it never reports a local that some state shows initialized) and therefore
  cannot produce a false `E0401`, at the cost of missing an uninitialized read on such a cycle.

## Review round 1 — findings and dispositions

Reviewer `del_mx9zcy0d_w7g7` (model `opencode-go/hy4-flash`, independent context) returned
`NEEDS_CHANGES`: 0 critical, 3 major, 2 minor. Full result: `reports/m17/review-round1.txt`.

| ID | Severity | Finding | Disposition |
|----|----------|---------|-------------|
| M17-1 | major | `src/sema/analyzer.cpp:966` reported `E0410` for assignment to an immutable binding, but `spec/compiler_toolchain_spec_v2_1/06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md:144` reserves `E0410` for unsafe operations and assigns immutable assignment to `E0409` | Fixed: the analyzer now emits `E0409`. `E0410` remains only for foreign calls outside `unsafe` (`analyzer.cpp:1435`, asserted by `tests/m13/source_and_backend_test.sh:119`). Probe `.tmp/m17verify/immutable_assign.lang` prints `error[E0409]` |
| M17-2 | major | Cycle widening can leave a loop local `kInitialized` without `kUninitialized`, so the `declaration` guard in `requireWrite` could stop suppressing a false `E0409` | Fixed: a declaration write is now exempt unless it reuses an initialized parameter local, which is the only case where a declaration can overwrite an existing binding. Probe `.tmp/m17verify/loop_let_continue.lang` (loop-local immutable `let` after a `continue` on the back edge) checks clean with rc=0; `tests/unit/ownership_test.cpp:928` (which requires exactly one `E0409` for a `let` overwriting a parameter local) still passes |
| M17-3 | major | No negative golden covered `E0503`, while the report claimed the code was exercised | Fixed: `tests/golden/negative/break_outside_loop.lang` and `continue_outside_loop.lang` added and registered in `tests/m2/golden_test.sh`; `./tests/m2/golden_test.sh build/debug/langc` prints "M2 golden checks passed" |
| M17-4 | minor | `tests/parity/cross_backend.sh` only compared backends, so a fixture rejected by both would still pass | Fixed: the harness honours `<fixture>.expected` (exit code must match, stderr must be empty) and all seven M17 fixtures carry one. Injected failure check: with `while_sum.expected` set to `44` the harness reports `FAIL while_sum.lang: exit 45, expected 44` and one failure; restored to `45` it passes 7/7 |
| M17-5 | minor | `fn main() -> i32 { break; }` also emitted a secondary `E0301` | Fixed: an out-of-loop `break`/`continue` marks the block as diverging, so only `E0503` is reported (probe `break_e0301.lang`) |

Reviewer verdict reference: `reports/m17/review-round1.txt`.

## Review round 2 — PASS

A fresh reviewer context (`del_mxa4x3nu_t5f7`, model `opencode-go/hy4-flash`) inspected the
post-fix diff `reports/m17/m17.diff` (sha256 `0923c38d19ac5d9d9baae86ba361d9f2b2a424faa2a5e9f8ecefee7cb5417b04`,
matching `reports/m17/hashes.txt`) and returned:

```text
MILESTONE: M17
VERDICT: PASS
CRITICAL: 0  MAJOR: 0  MINOR: 0
FINDINGS: NONE
```

Full result: `reports/m17/review-round2.txt`.

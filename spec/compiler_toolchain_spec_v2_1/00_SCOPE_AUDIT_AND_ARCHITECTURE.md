# Compiler / Toolchain — Scope Audit and Architecture v2.1

**Compiler implementation:** C++20  
**Compiled language:** A new statically typed systems language (project name remains open)  
**Initial target:** `x86_64-unknown-linux-gnu`, ELF64, x86-64-v1 baseline  
**Calling conventions:** documented private language ABI plus a deliberately limited System V AMD64 C ABI  
**Release objective:** a complete compiler for a bounded language specification, not a feature-for-feature replacement for Rust, C++, LLVM or GCC.

## 1. Re-audit summary

Earlier revisions had a sound direction but left several items as outline-level freeze work. v2.1 incorporates concrete syntax, algorithms, instruction/operand contracts, fixture definitions and acceptance gates for the five named groups, plus additional consistency decisions:

1. Full grammar, operator precedence, expression evaluation order, type/coercion rules, pattern syntax and exhaustiveness checking.
2. MIR place/loan representation, powerset definite-initialization, reference-carrier propagation, NLL loan liveness, outlives constraints, reborrowing and conditional drop flags.
3. Typed SSA instruction catalogue, verifier invariants, memory/effect model, pass API and per-pass correctness contracts.
4. x86-64 Machine IR operand algebra, opcode descriptors/pseudos, legal forms, condition-code mapping, scheduler dependencies, register constraints, linear-scan and graph-coloring allocation, spills and frame rules.
5. A testable scalar C ABI subset, private aggregate ABI, concrete C fixtures and linker integration.
6. Stable diagnostic codes and JSON schema, deterministic CLI command/flag contract, package/module resolution and exit codes.
7. Explicit target data layout, enum/struct representation, floating-point comparison semantics, integer edge cases and pointer/unsafe boundaries.
8. LLVM lowering restrictions, DWARF/GDB boundary, build reproducibility, resource limits and fair benchmark protocol.
9. Callable closure bounds, function-address IR, unit-parameter ABI behavior and exact unsafe pointer-offset semantics.
10. Closure hidden-argument ordering, `unit`/C `void` mapping, local drop-flag state, stack-argument slots and deterministic symbol policy.
11. System V-compatible stack argument layout: after independent source-order register assignment, the callee-visible memory-assigned subsequence is in source order at increasing addresses, with the first memory-assigned argument at `[rsp+8]`; the ABI describes stack passing as a conceptual right-to-left push, while the compiler reserves the complete outgoing area and may populate slots in any order; alignment padding is at the high-address end.
12. Explicit compiler CLI option validity, process exit/signal behavior, diagnostics ranges and fixed resource limits.
13. Exact source-level hosted entry-point signature and wrapper emission boundaries.
14. Match temporary ownership, payload transfer and destruction semantics; a single consistent logical drop-flag rule.
15. Complete integer, floating-point, character, function-item and raw-pointer cast rules, stable borrow-diagnostic mapping and explicit machine block layout/branch optimization.
16. A repository architecture that carries the original project decomposition into implementation, testing, fuzzing and benchmark directories.
17. Cross-stage reconciliation of match-temporary drop order, active-payload ownership transfer, closure `Copy` status and enum destructor ordering.
18. Explicit machine predicate inversion and correct classification of the private-ABI unit-parameter fixture.
19. Constant-item storage identity, restricted compile-time evaluation, cycle/trap diagnostics and fixed CTFE resource limits.
20. Array-list/repeat evaluation order, empty-struct layout/addressability, and explicit rejection of top-level function overloading and `const fn`.
21. Explicit unsafe-context rules for unsafe calls, raw-pointer operations, foreign imports and `unsafe fn` bodies, with stable `E0410` diagnostics.
22. End-to-end fat-reference representation for `&str`, `&[T]` and `&mut [T]`: logical pointer/length pair, shared carrier identity, MIR liveness, SSA paired phis, descriptor load/store, bounds proofs, Machine IR bundles and private-ABI indirect descriptor passing.
23. String-literal static storage/type/byte-length contract, fixed-array-to-slice unsizing, array/slice indexing rules and explicit rejection of `str`/`String`/`Vec`/raw-pointer indexing syntax.
24. Precise module identity, source-file resolution, item-only imports, aliasing, visibility, qualified-path and module-cycle rules.
25. Closure-environment per-capture state/drop flags required for safe `FnOnce` capture moves, while preserving the prohibition on ordinary source-level partial moves.
26. Explicit public/trait/C-export return annotations, C-import implicit `unit`/`void` result, lossless comment trivia for formatting and parser validation of tuple-index integer tokens.
27. A source/IR-consistent raw-pointer cast matrix, including safe reference exposure and qualifier weakening, unsafe reinterpretation, `usize` address casts and explicit exclusions.
28. A complete `--module-root` CLI option contract, consistent missing-module versus missing-item diagnostics, and aligned public standard-library module exports.

The documents form a **v2.1 specification contract** for the stated subset. This is a specification package, not an implemented compiler. A feature is not in scope unless the language document defines its semantics and the relevant IR/backend documents define its lowering and tests.

## 2. Project definition

Build a complete compiler and supporting toolchain for a compact, statically typed systems language. The flagship implementation must independently own its frontend, semantic analysis, HIR/MIR/SSA, verifier, optimizer, Machine IR, x86-64 backend, runtime integration and validation infrastructure.

LLVM is an early executable backend and a differential reference. It is not permitted to replace the custom source semantics, typed IR, optimizer or final native backend. The final custom-backend build must not invoke LLVM during compilation.

“Complete” means complete for the documented language and ABI subset. It does not mean production-language ecosystem parity or full platform ABI coverage.

## 3. Release scope

### Tier A — vertical slice and mandatory foundation

- Lexer, parser, AST, source manager and recoverable diagnostics.
- Name resolution, type checking, local inference, restricted constant evaluation (Language Spec §5.5) and trait resolution for the documented subset.
- Typed HIR, ownership-aware MIR, move/initialization analysis, borrow checking and drop elaboration.
- Typed SSA IR, CFG, dominators, liveness, verifier and deterministic pass manager.
- Working reference evaluator and LLVM lowering for end-to-end progress.
- Core scalar/CFG optimizations.
- x86-64 Machine IR, instruction selection/legalization and textual assembly emission for an integer scalar subset.
- CLI `check`, `build`, `run` and IR/assembly emission.
- Unit, integration, golden, property, differential and regression tests.

### Tier B — required for the exceptional flagship release

- Non-lexical lifetime checking for the precisely documented borrow subset; explicit reborrow and outlives tests.
- Static traits/generic bounds, monomorphization, closures with explicit capture modes, built-in `Copy` and restricted user `Drop`.
- Conditional drop flags and correct destruction on every normal control-flow exit.
- Full typed SSA instruction catalogue and verifier error coverage.
- A substantial independent optimizer: SCCP, DCE/ADCE, GVN/CSE, stack-slot promotion, SROA, conservative alias analysis, LICM, induction-variable simplification and budgeted inlining.
- Custom x86-64 backend for the supported language subset, including scalar SSE2, local dependency-aware scheduling, linear-scan then graph-coloring allocation, spills, frame lowering, deterministic machine block layout/branch simplification and ABI correctness.
- ELF PIE output through GNU-compatible assembler and system C++ compiler-driver linker.
- Scalar/pointer C interoperability, private aggregate calling convention and executable ABI fixtures.
- DWARF line tables and call-frame information sufficient for GDB source stepping and stack inspection; `perf`-usable profiling builds.
- Runtime and core standard library (`Option`, `Result`, `String`, `Vec`, basic I/O and allocation interface).
- Fuzzing, randomized valid-program generation, regression minimization and reproducible performance study.

### Tier C — stretch only after Tier A/B is stable

JIT, deoptimization, LTO, PGO, parallel/incremental compilation, a second architecture, WebAssembly, GPU backend, self-hosting, dynamic trait objects, async/await, atomics/concurrency, unwinding, direct ELF writer, language server and package registry.

Do not make Tier C work a condition for the flagship release.

## 4. Authoritative pipeline

```text
source files
  -> source manager / lexer / parser
  -> AST
  -> name, type and trait resolution
  -> typed HIR (generic templates checked here)
  -> monomorphize reachable concrete instances
  -> MIR (places, moves, borrows, initialization state)
  -> move/definite-initialization analysis
  -> NLL borrow checking
  -> drop elaboration (including conditional drop flags)
  -> typed SSA IR
  -> verifier + analysis/pass manager + optimizer
       -> LLVM IR lowering (early/reference path)
       -> x86-64 Machine IR (final native path)
            -> legalization / selection
            -> local instruction scheduling
            -> liveness / register allocation / spills
            -> frame lowering
            -> deterministic machine block layout / fall-through and branch simplification
            -> assembly emission
  -> GNU-compatible assembler
  -> system C++ compiler-driver linker
  -> ELF PIE executable
```

Generic templates are type-checked in HIR under their declared bounds. Reachable concrete instances are monomorphized before MIR ownership analysis, so borrow/drop rules are checked with concrete `Copy`/`Drop` properties. Monomorphization has recursion and code-size limits.

## 5. Fixed implementation choices

| Area | Binding decision |
|---|---|
| Compiler implementation | C++20 |
| Build | CMake + Ninja |
| Runtime shim | Small C++20 runtime with a C ABI; language library is written in the new language where practical |
| Initial target | `x86_64-unknown-linux-gnu`, x86-64-v1 |
| Object format | ELF64 |
| Assembly | GNU assembler Intel syntax |
| Link | system `c++` driver with PIE; runtime linked as a static support library |
| Language IR | Custom typed HIR, MIR and SSA |
| Machine IR | Custom x86-64 representation with explicit implicit-operand/flag effects |
| Early/reference backend | Pinned LLVM release |
| Final backend | Custom x86-64 backend; no LLVM in final compilation path |
| C ABI | Scalar/pointer subset only; no variadic or by-value C aggregates |
| Internal aggregate ABI | Indirect by-value parameters; hidden `sret` pointer first, then closure environment pointer, then explicit parameters |
| Testing | CTest plus custom conformance/differential/fuzz harness |

## 6. Engineering and correctness rules

- The language reference is authoritative; compiler behavior must not be inferred from the host C++ implementation.
- Every AST/HIR/MIR/SSA/Machine IR representation has explicit invariants and a verifier where applicable.
- Every optimization pass documents preconditions, semantic preservation argument, required analyses, preserved/invalidated analyses and tests.
- All safe references are valid, aligned, non-null and within their declared borrow region. Unsafe raw-pointer operations have explicit preconditions.
- Whole-value moves are the default in v1; general partial moves are rejected except for the specified whole active-payload transfer from a non-`Drop` enum match temporary into its binding. Definite initialization is tracked as a powerset of possible states (`Uninitialized`, `Initialized`, `Moved`) so diagnostics distinguish uninitialized reads, use-after-move and path-dependent states. Exactly one logical drop flag exists for each local with `needs_drop(T)`; physical storage may be optimized away only when its value is proven at every reachable use.
- Panic/trap aborts the process; there is no stack unwinding and no destructor execution during panic.
- No source-level atomics, data-race semantics, language threads or exceptions in v1.
- Compiler input limits prevent unbounded parser recursion, constant evaluation and monomorphization.
- Use RAII, explicit ownership, stable IDs/handles, deterministic output and ASan/UBSan CI. Use arenas only when their lifetime model is clear and profiling supports them.
- No unsupported “faster than GCC/Clang” claims. Benchmark results must disclose workload, source differences, compiler versions, flags, hardware, raw measurements and variability.

## 7. Acceptance definition

The flagship is complete only when it can compile nontrivial programs in the documented language subset into native x86-64 ELF PIE executables using the custom backend; pass language, ownership, IR, backend and ABI conformance tests; support the stated standard-library/runtime subset; be debugged in GDB; and produce reproducible benchmarks and test reports.

The LLVM path and custom path must agree with the reference evaluator on generated and curated supported programs. Every discovered defect becomes a minimized regression test. A large checklist without correctness evidence is not completion.


## 8. Repository architecture

The implementation repository uses explicit module boundaries. The exact C++ class/file split may evolve, but these ownership boundaries and test families are required; do not collapse the compiler into one translation unit or a monolithic `Compiler` class.

```text
compiler/
├── CMakeLists.txt
├── CMakePresets.json
├── cmake/
├── docs/
│   ├── 00_SCOPE_AUDIT_AND_ARCHITECTURE.md
│   ├── 01_LANGUAGE_SPEC.md
│   ├── 02_OWNERSHIP_AND_BORROW_CHECKER.md
│   ├── 03_IR_AND_OPTIMIZATION_SPEC.md
│   ├── 04_X86_64_BACKEND_SPEC.md
│   ├── 05_ABI_CONFORMANCE_FIXTURES.md
│   ├── 06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md
│   ├── 07_RUNTIME_AND_STANDARD_LIBRARY.md
│   ├── 08_EXECUTION_PLAN_AND_QUALITY_GATES.md
│   ├── 09_FINAL_AUDIT_AND_DECISIONS.md
│   ├── 10_ABI_FIXTURE_MANIFEST.json
│   └── 11_CHANGELOG_AND_CROSS_DOCUMENT_AUDIT.md
├── include/langc/
│   ├── support/ source/ diagnostics/ lexer/ parser/ ast/
│   ├── types/ resolve/ hir/ mir/ ownership/ borrow/
│   ├── ir/ analysis/ passes/ machine/ x86_64/ abi/
│   ├── runtime/ driver/
├── src/                 # matching implementation directories
├── runtime/             # C++20 hosted shim and C ABI exports
├── tests/
│   ├── unit/ integration/ golden/ property/ differential/ regression/
│   ├── language/ ownership/ ir/ optimizer/ backend/ cli/ abi/
├── fuzz/
│   ├── lexer/ parser/ typed_hir/ ssa/ machine_ir/
├── benchmarks/
│   ├── micro/ workloads/ baselines/ scripts/ raw/ results/
├── examples/            # compilable demonstrations and tutorial programs
├── tools/               # test runners, IR inspection and benchmark utilities
└── scripts/             # reproducible build, CI and packaging helpers
```

`include/langc` owns public internal interfaces; `src` owns implementations. The source manager and diagnostic model are shared infrastructure, while AST, HIR, MIR, SSA and Machine IR remain distinct representations. Each optimization pass has isolated tests. Fuzz targets are separated by trust boundary: source fuzzing must not bypass frontend validation, and internal IR fuzzing must invoke downstream stages only after the relevant verifier succeeds. ABI fixtures remain in `tests/abi/{c,lang,asm,results}` and are driven by the canonical JSON manifest. Benchmark scripts store raw samples separately from derived reports. CI definitions and dependency versions are checked in; third-party dependencies are minimal and pinned.

The repository tree is an architectural guide, not a requirement to create empty directories in advance. A directory is created when its milestone begins, but every required test category must exist by the relevant acceptance gate.

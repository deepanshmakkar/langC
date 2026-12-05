# Execution Plan, Validation Strategy and Quality Gates v2.1

**Goal:** Deliver a coherent compiler in layers. Correctness evidence is required continuously; features do not count as complete merely because they parse or emit code.

## 1. Development principles

1. Build an end-to-end vertical slice before implementing every advanced language feature.
2. Freeze the corresponding contract before implementing a subsystem.
3. Every stage produces tests and inspectable artifacts.
4. Keep LLVM as an early executable backend/reference while the independent optimizer and native backend mature.
5. Do not let the native backend's complexity block frontend, semantics and optimizer validation.
6. Keep a written “supported / unsupported / experimental” matrix current.

## 2. Milestones and gates

### M0 — Contract freeze

Artifacts: v2.1 scope, language, ownership, IR, backend, ABI fixtures/manifest, CLI/diagnostics and runtime documents.

Gate: no unresolved semantic ambiguity for the vertical-slice subset. Every accepted source construct has a typing rule and a planned HIR/MIR/IR lowering. The unsafe-context rules, fat-reference pair representation, string/slice semantics, array/slice indexing, closure per-capture cleanup and module/import resolution are part of the frozen contract.

### M1 — Build and repository foundation

Implement CMake/Ninja C++20 compiler skeleton, C++20 runtime target, CI, formatting, sanitizers, stable IDs, error/result infrastructure and test harness.

Gate: clean Debug/Release/ASan/UBSan builds on documented Linux toolchain; deterministic version report.

### M2 — Vertical-slice frontend

Implement source manager, spans, lexer, parser, AST, human/JSON diagnostics and a minimal grammar subset (functions, scalar types, locals, arithmetic, if, return).

Gate: positive/negative/golden tests; recoverable syntax errors; parser fuzz target; no codegen from error nodes.

### M3 — Names, types, HIR and reference evaluator

Implement module loading, visibility, name resolution, type checking, local inference, explicit casts, typed HIR and a tree-walking evaluator.

Gate: conformance fixtures for the initial type subset; evaluator matches hand-calculated expected values and trap behavior.

### M4 — First executable through LLVM

Lower typed HIR through a real minimal MIR, run the move/init analysis and no-op borrow/drop stages for the initial subset (which excludes references and Drop-bearing values), lower to project SSA, then LLVM IR; link with C++20 runtime; support `build`, `run` and `emit=llvm-ir`. No accepted construct may bypass the authoritative pipeline.

Gate: nontrivial end-to-end programs compile and execute; evaluator/LLVM results agree. This is an MVP checkpoint, not the flagship completion.

### M5 — MIR and ownership baseline

Implement locals/places/projections, move operations, definite-initialization lattice, CFG fixed point, whole-local drop flags and basic drop insertion.

Gate: use-after-move, reinitialization, conditional initialization and exact destructor-count tests pass.

### M6 — Borrow checker and NLL

Implement loan provenance, thin/fat reference carriers, reference liveness, fixed-array-to-slice coercion, place overlap, bounds-check MIR, conflict checking, reborrowing, outlives constraints and diagnostic labels.

Gate: full ownership checker corpus in `02_OWNERSHIP_AND_BORROW_CHECKER.md` passes, including branch/loop NLL, escaping reference rejection, disjoint-field loans, fat-reference pair preservation and slice-coercion lifetime tests.

### M7 — Generics, traits and closures

Implement generic templates/bounds, coherence, static method lookup, monomorphization budgets and explicit closure capture modes with `Fn`/`FnMut`/`FnOnce` call checks. Add per-capture initialization/move/drop states for generated `FnOnce` environments.

Gate: positive/negative generic and trait fixtures; overlapping impl rejection; monomorphization recursion limits; closure capture/lifetime tests; `FnOnce` multiple-capture move and reverse-order residual cleanup tests.

### M8 — Typed SSA and verifier

Implement typed values/instructions, paired fat-reference values/phis, bounds proofs, phi nodes, dominators, liveness, SSA construction/destruction and complete verifier.

Gate: every instruction family has type/operand/effect tests; fat-reference pair construction/load/store/merge and bounds-guard dominance tests pass; loops, critical edges and irreducible CFG tests pass; verifier catches injected invalid states.

### M9 — Optimizer framework and core passes

Implement deterministic pass manager, analysis dependencies/invalidation, IR dumps, timing, constant folding, instruction combining, CFG simplification, SCCP, DCE and GVN/CSE.

Gate: verifier before/after every pass; randomized IR invariant tests; optimized/unoptimized differential execution; checked arithmetic, strict FP and trap-order tests.

### M10 — Advanced optimizer

Implement stack-slot promotion, SROA, conservative alias analysis, ADCE, loop canonicalization, LICM, induction-variable simplification, budgeted inlining and only justified memory transformations.

Gate: each pass has isolated tests, correctness argument, benchmark before/after and explicit limitations. No pass ships solely for checklist completeness.

### M11 — Machine IR and initial x86-64 backend

Implement opcode/operand descriptions, machine verifier, instruction selection/legalization for integer scalar subset, paired fat-reference GPR bundles and descriptor loads/stores, branch lowering, function entry/exit and GNU assembly emission.

Gate: generated integer-only binaries run natively without LLVM. All emitted machine instructions have description-table entries and tests.

### M12 — ABI, runtime and language coverage

Add scalar SSE2 operations, calls/returns, stack args, PIC/PIE, C ABI subset, private aggregate ABI (including fat-reference descriptor arguments/returns), C++20 runtime, core library and C harnesses.

Gate: ABI fixture suite passes in both directions, including ABI-L18–L20; runtime/Vec/String/File ownership and fat-reference descriptor tests pass; unsupported C ABI signatures diagnose explicitly.

### M13 — Scheduling and linear-scan allocation

Implement dependency-aware local scheduler, machine liveness/live intervals, linear scan, fixed-register constraints, spill slots and frame lowering.

Gate: scheduler dependency suite passes; schedule on/off results agree; high-pressure/call/loop fixtures pass; ABI and stack alignment suite passes.

### M14 — Graph-coloring allocator and backend hardening

Implement interference graph, coalescing, simplify/freeze/spill selection, iterative spill rewrite, deterministic machine block layout/fall-through selection/branch simplification and machine verification after allocation.

Gate: compare against linear scan on same corpus; all correctness tests pass; report spills, moves, frame size, code size, compile time and runtime. Retain both allocators for comparison.

### M15 — Debug info and developer tools

Implement DWARF line tables/call-frame info, GDB stepping, formatter, test runner, CLI JSON diagnostics, `--dump-passes`, `--time-passes`, scheduler DAG dumps and `perf` workflow.

Gate: CLI golden tests, formatter idempotence, test isolation, GDB source stepping/stack traces and usable profiling output.

### M16 — Fuzzing, benchmarking and release

Add malformed-input fuzzing, valid-program generation, IR randomization, regression minimization, benchmark harness, raw data publication, docs and feature matrix.

Gate: reproducible release build, no known correctness regressions, stable conformance suite, complete benchmark methodology, supported/unsupported matrix and demonstration described in §7.

## 3. C++ implementation standards

- C++20 for the compiler and hosted runtime shim.
- RAII for resources, explicit ownership and no unmanaged owning raw pointers.
- Stable IDs/handles for symbols, types, blocks, locals, loans and SSA values.
- Prefer typed error/result return paths; internal compiler errors must be distinguished from source errors.
- Avoid global mutable state; compiler context is per invocation.
- Deterministic iteration/output independent of hash-map iteration order.
- `clang-format`, `clang-tidy`, compiler warnings and static analysis in CI.
- ASan/UBSan mandatory; TSan is not a v1 release gate because the compiler/runtime do not claim concurrent execution.
- Arena allocation only where lifetime and profiling justify it; no premature custom allocator framework.

## 4. CI matrix

Per change:

1. Configure/build Debug and Release.
2. Run unit/integration/golden tests.
3. Run all relevant IR/MIR/backend verifiers.
4. Run ASan/UBSan test build.
5. Run differential tests for supported programs.
6. Run ABI/runtime smoke fixtures.
7. Check formatting and static analysis.

Nightly:

- Longer lexer/parser/IR fuzzing.
- Randomized valid-program generation and cross-backend differential execution.
- Stress tests for deep nesting, large functions, monomorphization blow-up limits and register pressure.
- Benchmark smoke set (full suite on release candidates).

## 5. Security and robustness limits

- Parser nesting depth is capped at 512 syntactic nesting levels; reaching the cap produces `E0103`, not stack overflow.
- Restricted constant evaluation follows Language Spec §5.5. It is capped at 1,000,000 evaluator steps per constant, evaluator recursion depth 128 (counting nested expression evaluation and constant-dependency evaluation, not source-function calls, which are forbidden), and 64 MiB of evaluator-owned allocations per package. Exceeding any cap produces `E0703`; a cycle, forbidden/non-constant operation or compile-time trap produces `E0305`.
- Monomorphization is capped at depth 64 and 10,000 concrete instances per package (Language Spec §13); exceeding a cap produces `E0703`.
- Hard v1 input limits are 16 MiB per source file, 1,000,000 tokens per package and at most 100 diagnostic records per invocation. If further diagnostics would exceed the cap, at most 99 ordinary diagnostics are emitted and the final (100th) record is `E0705`; no later diagnostics are emitted. Exceeding a source-byte or token limit produces `E0704`. The limits are fixed and cannot be raised by command-line options, environment variables or a configuration file in v1. A user configuration-file interface is deferred; no such file is part of the v1 CLI contract.
- Subprocess execution uses argument arrays, never shell interpolation.
- Fuzz malformed files and corrupted internal IR separately. Internal IR fuzzing must not invoke native code unless the verifier passes.
- No arbitrary code execution occurs during `check`; `run` and `test` deliberately execute compiled user programs and should support a timeout in the harness.

## 6. Evaluation and benchmark protocol

### 6.1 Correctness comparisons

Primary comparison: same language source through reference evaluator, LLVM path and custom native path. Compare return values, observable output and trap behavior. Keep the supported feature intersection explicit.

### 6.2 Performance comparisons

GCC/Clang cannot compile the new language. Compare equivalent algorithm implementations in C/C++ and the new language; disclose source-level differences and align semantics/overflow behavior as closely as possible. Also compare custom O0/O1/O2, LLVM-lowered path, optimizer pass on/off, scheduled/unscheduled code and linear scan/graph coloring.

Measure:

- Runtime per workload.
- Compile wall time and peak RSS.
- Executable size and generated instruction count.
- Spill/reload counts and register moves.
- Pass-level time and contribution.
- Allocation and memory-intensive behavior.

### 6.3 Benchmark validity

- Select public benchmarks with compatible licensing and include small compiler-specific microbenchmarks.
- Record repository commit, source hash, target, compiler versions, flags, CPU model, microcode where available, kernel, libc, memory, governor/turbo state where controllable, commands, warm-up and repetition policy.
- Publish raw samples and summary statistics; use per-workload charts/tables and report variance/outliers.
- Avoid noisy mixed-load environments and thermal throttling; randomize run order where appropriate.
- Do not publish a single aggregate speed claim without explaining weighting and workload selection.

## 7. Final demonstration and admissions presentation

A reviewer should be able to clone/build and reproduce a short demo that:

1. Compiles a generic program using structs/enums, ownership and references.
2. Shows typed HIR and ownership-annotated MIR.
3. Shows SSA before/after named optimization passes and pass timing.
4. Shows x86-64 Machine IR and emitted assembly.
5. Links an ELF PIE executable and calls a C function through the documented FFI subset.
6. Runs and debugs the program in GDB.
7. Runs the conformance/differential suite and one benchmark command.

Repository front page must include architecture, supported feature matrix, build instructions, quick demonstration, design documents, tests, benchmarks, limitations and known issues. Provide a technical write-up explaining the algorithms and tradeoffs; do not claim production readiness or compiler superiority without evidence.

## 8. Release-blocking quality gates

- Language: grammar, precedence, typing, numeric, match, module/import, return-annotation, unsafe-context, string/slice/indexing and attribute conformance.
- Ownership: no use-after-move, uninitialized read, dangling safe reference, conflicting loan, double drop or missed normal-exit drop; `FnOnce` closure environments destroy every remaining capture exactly once.
- IR: verifier rejects malformed CFG, phi, type, dominance, effects, memory, fat-reference pair/descriptor and call forms.
- Optimizer: all pass-specific preconditions and semantic tests; differential equality with O0/reference.
- Backend: all emitted opcodes legal for x86-64-v1; physical constraints, fat-reference pair spills/loads, flags, stack frames and spills correct.
- ABI: C caller/callee bidirectional scalar suite and private aggregate fixtures (including fat-reference descriptors) pass; PIE/ASLR and baseline CPU tests pass.
- Debug: GDB line stepping and stack inspection work for documented subset.
- Runtime: allocation and resource destruction tests pass, including conditional initialization and move/drop counters.
- Toolchain: stable CLI/diagnostics, formatter idempotence, test discovery and deterministic output; root `main`/generated test entry dispatch is tested for every output mode.
- Evaluation: raw reproducible benchmark data and methodology included.

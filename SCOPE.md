# langc Project Scope and Executable MVP Authorization

**Status: APPROVED 2026-11-13 — implementation authorized within this bounded MVP scope; approval recorded in `PROJECT_LEDGER.md` (D04).**

## 1. Objective and authority

Deliver a small but genuine source-to-executable vertical slice. This is an MVP
checkpoint, not a replacement for, or reduction of, the v2.1 flagship specification.
A v2.1 feature excluded from this MVP is deferred to its normative milestone; a
feature that v2.1 itself explicitly excludes remains excluded. This MVP does not
change the v2.1 roadmap tiers or language contract. Time pressure does not waive
correctness, testing or review gates.

Authority order:

1. `spec/compiler_toolchain_spec_v2_1/` is the normative language and architecture
   contract and is read-only.
2. Root-level `SCOPE.md` defines the narrower feature subset authorized for the
   MVP only after owner approval.
3. `AGENTS.md` defines implementation, review and handoff rules.
4. `PROJECT_LEDGER.md` records status, decisions, blockers and evidence.

All accepted syntax and semantics must be a strict subset of the normative v2.1
specification. The implementer must not invent, approximate or silently reinterpret
language semantics. The repository root is the canonical location of this file;
`AGENTS.md`, `PROJECT_LEDGER.md` and `README.md` must refer to `SCOPE.md`, not
`docs/SCOPE.md`.

## 2. Target and implementation

- Compiler and hosted runtime shim: C++20.
- Build: CMake + Ninja.
- Target: `x86_64-unknown-linux-gnu`, ELF64, x86-64-v1.
- Executable output: Linux ELF PIE.
- LLVM is the first executable/reference backend only. The project must own the
  frontend, typed HIR, MIR, MVP typed SSA/verifier and semantic validation stages;
  full normative SSA/verifier coverage remains a later milestone.
- Link through the system GNU-compatible `c++` compiler driver with PIE options.
- Development and acceptance builds run in the documented Linux environment (Debian
  under WSL 2 for the owner workstation).

## 3. Accepted source-language subset

One root source file and one compilation unit. The source contains top-level function
definitions only; there are no module declarations or imports. All operators use v2.1
precedence and associativity; comparisons remain non-associative. The accepted function
form has no visibility, attribute, safety or ABI modifier; parameters and return types
are explicit. Local declarations use only a single identifier pattern:
`let IDENT [: i32 | bool] = expression;`. Destructuring and all other patterns are
excluded.

### Declarations and types

- Functions have explicitly typed parameters and an explicit result type.
- Parameter types: `i32` and `bool` only. `unit` parameters are excluded from the MVP.
- Result types: `i32`, `bool` and `unit`.
- Direct calls to statically named functions defined in the same source file. No
  function values, function pointers, methods or overloads.
- Local immutable `let` bindings with an initializer and an optional explicit `i32`
  or `bool` annotation. Local inference is limited to these types.
- `unit` is supported as a function result, block result and `()` expression; it is
  not a parameter or local-binding type in this MVP.
- Function names and local names follow the v2.1 lexical and name-resolution rules.
  Duplicate names are `E0202`; unresolved names are `E0201`. Lexical scoping and
  shadowing follow the v2.1 rules.

### Expressions and statements

- Integer literals and boolean literals (`true`, `false`), local names, parentheses,
  direct function calls and `()`.
- Integer literals use only the v2.1 forms and range rules, restricted to unsuffixed
  literals or the `i32` suffix. Unsuffixed literals default to `i32`.
- Unary integer negation. Negating a runtime `i32::MIN` value traps; the directly
  negated minimum-magnitude literal exception is handled exactly as described below.
- Checked `i32` arithmetic: `+`, `-`, `*`, `/`, `%`.
- `i32` equality and ordered comparisons: `==`, `!=`, `<`, `<=`, `>`, `>=`.
  `bool` supports equality and inequality only.
- `if`/`else` expressions. The condition must be `bool`; both branches are required
  and their result types must unify. The MVP form is
  `if condition { ... } else { ... }`; an `if` without `else` is outside the MVP subset.
- Blocks support `let` statements, explicit `return` statements, unit-returning direct
  call statements and an optional tail expression. A final expression without a
  semicolon is the block value; a block without a tail expression has type `unit`.
- `return expression;` must return the declared function result type. `return;` is
  permitted only in a `unit`-returning function.
- An expression statement is restricted to a direct call whose result type is `unit`.
  Non-unit expressions must be used as an initializer, return value, operand or tail
  expression.
- A block's tail expression and an `if`/`else` expression take their value from the
  selected final expression/branch.
- Function callees are statically named; arguments and operands evaluate left-to-right
  exactly as specified in v2.1.
- No implicit numeric conversions.

### Executable entry point

For executable output, require exactly one eligible root-level function:

```text
fn main() -> i32 { ... }
// or
fn main() -> unit { ... }
```

It must be non-generic, non-`extern`, safe, named exactly `main`, declared in the root
source module, have no parameters, and return exactly `i32` or `unit`, matching
Language Spec §16. It must be private in this MVP because `pub` is excluded. The
compiler emits the specified C ABI `int main(int argc, char** argv)` wrapper; `unit`
maps to process status zero, and an `i32` result maps to the low eight bits of the
process status. The wrapper calls the mangled source function using the private
language ABI; it is not the source function's own ABI. Do not synthesize a source-level
`main` or accept an imported, unsafe, generic or otherwise ineligible entry point.

### M13 owner-approved source-level extension (2026-11-29)

Owner authorization `m08061` extends the accepted source subset for M13 only, as recorded in §12. The M13 subset is the §3 subset plus:

- Scalar types `i8`, `i16`, `i32`, `i64`, `u8`, `u16`, `u32`, `u64`, `isize`, `usize`, `f32` and `f64`. `isize`/`usize` are 64-bit on the target. Integer literals accept the v2.1 suffixes and decimal, hexadecimal and binary forms with `_` separators; floating literals accept the v2.1 decimal forms and `f32`/`f64` suffixes. Unsuffixed integers keep the §3 default only where no expected type exists; otherwise they infer from context without implicit numeric conversion.
- Checked integer arithmetic and ordered/equality comparisons for equal-typed integer operands; IEEE `+`, `-`, `*`, `/` and ordered/equality comparisons for equal-typed floating operands; unary negation for signed integers and floats; and explicit scalar casts across the supported integer/float width and signedness boundaries. Integer `%`, bitwise and shift operators are included for integer operands with the v2.1 checks. Integer overflow, division by zero, signed-minimum negation/division traps and float division by zero follow v2.1 semantics; no fast-math assumptions are made.
- `extern "C" fn name(...);` declarations and `extern "C" { ... }` blocks, plus `extern "C" pub fn` definitions with bodies. C-compatible parameter and result types are limited to the supported integer/float scalars and `bool`; pointers, function-pointer interop, variadics, `long double`, by-value aggregates, references, `char`, `str` and generic types remain rejected. Foreign imports are always unsafe to call; C-exported definitions use the declared call safety.
- `unsafe { ... }` expressions. M13 uses them only to authorize calls to foreign imports: a call to an `extern "C"` declaration is `E0410` unless lexically inside an unsafe block; an `unsafe fn` body is not itself an unsafe context. Raw-pointer construction, casts, offset and dereference, and other unsafe operations are not part of this M13 amendment.
- Module declarations and `use path [as alias];` import one public item. Bundled paths `core`, `alloc`, `io`, `fmt` and `math` are reserved; M13 implements the bundled scalar/core and math facilities needed by its canonical fixtures. Non-bundled module roots are not authorized by this amendment and continue to require the existing separate `--module-root` contract.

This extension does not authorize structs, enums, traits, generics, closures, loops, `match`, arrays, slices, strings or `Vec`/`String` sources in M13, and does not remove any existing §3 restriction except as explicitly listed above. It does not change the normative specification or authorize M14+.

## 4. Required lexical and semantic behaviour

- Source encoding, identifiers, keywords, comments, integer literal forms and source
  positions follow Language Spec §§2.1–2.4. Identifiers are ASCII; source is UTF-8.
  The lexer retains comments/whitespace in its trivia stream as required by the
  language contract.
- Source spans use byte offsets. Diagnostics use 1-based line and Unicode-scalar
  column numbers; tabs advance to the next four-column boundary; end positions are
  exclusive.
- Enforce all v2.1 hard input limits: 16 MiB per source file, 1,000,000 tokens per
  compilation unit (the single source file in this MVP) and at most 100 diagnostic
  records per invocation. On the diagnostic cap, emit at most 99 ordinary records
  followed by the final `E0705` record. Byte/token-limit violations use `E0704`; parser nesting beyond 512 levels
  uses `E0103`. These limits cannot be raised through options or environment variables.
- Unsuffixed integer literals default to `i32`. The directly-negated signed-minimum
  literal exception is implemented exactly as specified; a positive out-of-range
  literal is rejected. Runtime unary negation of `i32::MIN` traps.
- Addition, subtraction and multiplication trap on signed `i32` overflow.
- Division and remainder trap on division by zero and `i32::MIN / -1`.
- Signed division truncates toward zero; remainder has the sign of the dividend.
- Integer overflow and division traps abort. No unwinding or destructor execution
  occurs on a runtime trap, consistent with Language Spec §9.
- `if` branches must unify to one result type. A block without a tail expression has
  type `unit`.
- Function calls evaluate the statically named callee and arguments in the v2.1
  specified order; arguments and all operands evaluate left-to-right.
- Invalid syntax produces the applicable lexical/parser diagnostic. A syntactically
  valid v2.1 feature excluded from this MVP is rejected as unsupported (normally
  `E0701`); it is never silently accepted, ignored, reinterpreted or sent to code
  generation.

### MVP diagnostic code bindings

| Condition | Required diagnostic |
|---|---|
| Invalid UTF-8 source sequence | `E0001` |
| Invalid numeric literal, suffix or range | `E0002` |
| Unexpected token or malformed supported grammar | `E0101` |
| Unterminated block comment or string | `E0102` |
| Invalid string/character escape or Unicode scalar | `E0003` |
| Parser nesting limit | `E0103` |
| Unresolved function/local name | `E0201` |
| Duplicate function/local declaration | `E0202` |
| Type mismatch | `E0301` |
| Valid v2.1 feature excluded by this MVP | `E0701` |
| Source byte/token limit | `E0704` |
| Diagnostic-count limit | `E0705` |
| Missing or ineligible executable `main` | `E0604` |
| `run` child timeout | `E0801` |

Unused local bindings or parameters produce the v2.1 `W0001` warning; names beginning
with `_` are exempt. Warning text and ordering follow the v2.1 diagnostics contract.

### MVP typing and lowering obligations

| Source construct | MVP typing rule | Required lowering responsibility |
|---|---|---|
| Function parameters/results | Parameters are `i32`/`bool`; results are `i32`/`bool`/`unit`. | Typed function signature in HIR; scalar arguments/results follow private language ABI §10.1. |
| Local `let` | Initializer must type-check as `i32` or `bool`; an explicit annotation, when present, must match. | Typed local in HIR/MIR; reads must be proven initialized. |
| Integer/bool literals | Integer inference/range rules follow Language Spec §2.3; bool literals have type `bool`. | Typed constants; preserve checked semantics. |
| Direct function call | Exact arity and argument types; result is the declared function result. | Direct call in HIR/MIR/SSA using the private language ABI. |
| Unary `-` | `i32` only. | Checked negation; trap on runtime overflow. |
| `+ - * / %` | Both operands `i32`; result `i32`. | Checked arithmetic and specified division/remainder traps. |
| `== !=` | Both operands have the same type, either `i32` or `bool`; result `bool`. | Correct scalar comparison. |
| `< <= > >=` | Both operands `i32`; result `bool`. | Signed scalar comparison. |
| `if/else` | Condition `bool`; both branch block results unify to `i32`, `bool` or `unit`. | Explicit control flow and merge/result representation in MIR/SSA. |
| Block | Tail expression determines the result; no tail expression means `unit`. | Explicit block/control-flow result in HIR/MIR/SSA. |
| `return` | Returned value matches the function result; bare `return;` only for `unit`. | Explicit terminator/control-flow exit; validate reachable function exits. |

Every accepted construct must have tests and an explicit lowering path through each
project-owned representation. These obligations are not permission to bypass HIR,
MIR or SSA.

Normative language references: `01_LANGUAGE_SPEC.md` §§2.1–2.4, 3–5, 9, 10.1, 16 and 17;
`04_X86_64_BACKEND_SPEC.md` §10.1 for the private language ABI.

## 5. Explicit MVP exclusions — deferred, not removed

Reject these explicitly. Use the v2.1 diagnostic category/code where applicable.

- Multiple source files, packages, modules, `module` declarations, `use` imports,
  module loading and cross-module visibility. A compilation invocation accepts one
  root source file only; it does not discover child modules.
- `pub`, `unsafe`, `extern`, FFI and attributes.
- Mutable bindings/parameters (`var`, `mut`) and assignment/reassignment.
- Loops, `break`, `continue` and `match`.
- Floats, chars, strings, `never`, and integer types other than `i32`.
- Unit-typed parameters and local bindings.
- Tuples, arrays, structs, enums, pointers and references.
- Move-bearing values, borrowing, lifetimes, NLL and user-defined `Drop`.
- Generics, traits, trait resolution, closures and function pointers.
- Constants and compile-time evaluation (CTFE).
- Explicit casts (`as`), logical operators (`&&`, `||`, `!`), bitwise operators,
  shifts and all other operators not listed in §3.
- Methods, associated functions, operator overloading and function overloading.
- A custom optimizer and custom x86-64 backend.
- `test` and `fmt` commands; AST/HIR/MIR/SSA/Machine-IR dumps; object and assembly
  emission; optimizer selection and native-backend options.
- Full standard library, language I/O, debugger information, formatter and package
  manager.

Error or unsupported nodes must never reach code generation. No unsupported feature
may be represented by a placeholder that accidentally changes program semantics.

## 6. Mandatory compiler pipeline

The MVP pipeline is mandatory even though the accepted language has no references,
non-`Copy` values or user-defined destructors:

**M2 — Frontend**

`Source Manager/Spans → Lexer → Parser → AST → Human/JSON Diagnostics`

**M3 — Semantic analysis**

`AST → Single-file Name Resolution → Type Checking/Local Inference → Typed HIR → Reference Evaluator`

**M4 — Executable path**

```text
Typed HIR
  → Minimal MIR
  → Move/Initialization Analysis
  → Explicit No-op Borrow/Drop Stages
  → Minimal project-owned Typed SSA + MVP Verifier
  → LLVM IR
  → C++20 Runtime / Hosted Wrapper
  → System c++ Linker
  → Linux ELF PIE
```

- No AST-to-LLVM shortcut.
- MIR, move/initialization analysis, borrow/drop phase interfaces, SSA and verification
  must be real project-owned representations/passes, not wrappers around LLVM IR. The
MVP SSA/verifier covers every construct in this file; it does not claim completion of
the full M8 SSA/verifier milestone.
- Move/initialization analysis is a real project-owned pass over the MVP's local
  declarations and reads. All accepted local bindings have initializers and all
  accepted value types are `Copy`, so no source move or uninitialized-local case is
  expressible; the pass must still validate the resulting MIR invariants.
- Borrow checking and drop elaboration are explicit, verified no-op stages for this
  MVP subset; they are not deleted from the architecture.
- LLVM IR must be lowered from verified project-owned SSA.
- The runtime implementation in the MVP is limited to what the accepted subset and
  hosted executable wrapper require. The complete v2.1 runtime C ABI and standard
  library remain deferred to their specified milestones.

## 7. Required CLI outcomes

The MVP supports only the commands and options below. Other v2.1 commands, output
modes and options are deferred and must be rejected explicitly rather than silently
ignored.

- `langc version` and `langc --help`. `version` reports compiler version, git/build
  ID, target triple and LLVM version, or explicitly reports LLVM as unavailable.
- `langc check <file>` — at M4 completion, parse, resolve and type-check the source,
  lower through MVP MIR, run move/initialization and explicit no-op borrow/drop stages,
  construct and verify project SSA, then stop before code generation. It does not
  require a `main` function.
- `langc build <file>` — produce an executable (equivalent to `--emit=exe`); requires
  the eligible root `main` described in §3. Default output is `./a.out`.
- `langc build <file> --emit=exe` — same as the default executable mode.
- `langc build <file> --emit=llvm-ir` — run the mandatory project pipeline through
  verified SSA, then emit LLVM IR. It does not require a source `main`; default output
  is `./a.ll`.
- `langc run <file>` — build in a temporary directory and execute; requires the
  eligible root `main`. The child receives only `argv[0]`; language argument access is
  not implemented. The default run timeout is unlimited; a positive finite
  `--timeout=SECONDS` applies only to the child.
- `-o PATH` is supported only for `build` and selects its output file.
- `--diagnostic-format=human|json` is supported for `check`, `build` and `run`;
  default is `human`. JSON diagnostics emit one JSON object to stderr using v2.1
  schema version 1. Diagnostics always go to stderr.
- `--backend=llvm` may be supplied to `build` or `run`; LLVM is the only MVP backend
  and is the default. `--backend=native` is unsupported until the custom backend
  milestone. The target is fixed to `x86_64-unknown-linux-gnu`, x86-64-v1. LLVM
  code generation uses `-O0`; no optimizer-selection flag is supported in this MVP.
- `--timeout` on `run` reports `E0801` and returns 124. If the child exits normally,
  return its status (0–255); if terminated by signal N, return `min(255, 128+N)`
  and report the signal on stderr.
- Compiler command exit codes follow v2.1: 0 success, 1 source failure, 2 command-line/
  configuration/unsupported-target error, 3 internal compiler error, 4 assembler/linker
  or tool-invocation failure. `run` uses these same codes for compilation failures.
- Executable build/run with a missing or ineligible entry point reports `E0604`.
  Invalid command/option combinations fail explicitly. Unsupported commands (`test`,
  `fmt`), emit kinds (`obj`, `asm`, `ast`, `hir`, `mir`, `ir`, `machine-ir`) and options
  are errors; no option is silently ignored.

## 8. Milestones and acceptance

### M1 — Build and repository foundation

CMake/Ninja C++20 compiler skeleton; C++20 runtime build target; CI/build
configuration; `clang-format`, `clang-tidy`, compiler warnings and static analysis;
separate Debug, Release, ASan and UBSan configurations; stable typed IDs; typed
`Error`/`Result` infrastructure that distinguishes source errors from internal
compiler errors; unit-test harness; deterministic `langc version` report containing
compiler version, git/build ID, target triple and LLVM version or an explicit
unavailable marker.

**Gate:** documented Linux toolchain; clean Debug, Release, ASan and UBSan configure,
build and test runs; CI and quality checks pass; version report contains the required
fields; commands, exit codes and test counts are saved in `reports/m1/`. Scaffold
validation performed in another environment is not owner-environment M1 acceptance.

### M2 — Vertical-slice frontend

Source manager/spans, UTF-8 validation, lexer with retained trivia, parser, AST,
human and JSON diagnostics for the accepted subset. Syntax errors recover where
specified. Enforce all v2.1 hard source/token/diagnostic resource limits: 16 MiB per
source file, 1,000,000 tokens per compilation unit, 100 diagnostic records, and the
512-level parser nesting cap (`E0704`, `E0705`, `E0103`). Add positive, negative,
golden and parser-fuzz tests. Error/unsupported nodes must not reach code generation.

**Gate:** all frontend tests and parser fuzz smoke run pass; malformed input produces
bounded diagnostics rather than crashes or unbounded recursion; saved evidence is
reviewed independently.

### M3 — Names, types, HIR and reference evaluator

Single-file name resolution, duplicate/unresolved-name diagnostics (`E0202`/`E0201`),
type checking, local inference restricted to the accepted subset, typed HIR and a
tree-walking reference evaluator. Evaluate expected values and trap cases. No module
loader, visibility-across-modules, explicit casts, CTFE or trait resolution is
implemented in this MVP stage; those requirements remain deferred under the normative
v2.1 plan.

**Gate:** positive/negative semantic fixtures pass; evaluator results and traps match
hand-calculated expectations; no ill-typed or unsupported construct reaches HIR/codegen.

### M4 — First executable through LLVM

Implement the mandatory MIR, move/initialization analysis and explicit no-op borrow/drop
stages; project-owned typed SSA and verifier; LLVM IR lowering; the minimum required
C++20 runtime/hosted wrapper; and the CLI in §7. Link an ELF PIE with the system `c++`
driver. Compare reference-evaluator and compiled execution on the same test corpus,
including process results and trap behaviour.

**Gate:** nontrivial end-to-end programs compile and execute; output is a valid Linux
ELF64 PIE for the target; evaluator/LLVM results and traps agree; CLI entry-point and
non-entry-point rules match §7; all positive, negative and regression tests pass.

### Milestone review rule

A milestone passes only when its specified build/test gates pass, evidence is saved
under `reports/<milestone>/`, and the independent reviewer returns `PASS` on the
actual diff and evidence. The implementer/reviewer loop in root-level `AGENTS.md` repeats
without owner intervention until `PASS` or a genuine owner blocker. A reviewer
cannot waive a failed test or claim an unexecuted check passed.

## 9. Continuation from the MVP to the complete v2.1 project

The MVP is an accelerated, restricted vertical slice. It deliberately completes an
executable path before implementing every item in the original v2.1 M3 scope. This is
a sequencing shortcut for the first checkpoint, not a change to the normative
specification or its final architecture. **No deferred requirement is considered
cancelled, optional, or satisfied merely because the MVP passes.**

The normative source of truth remains `spec/compiler_toolchain_spec_v2_1/`, especially
`00_SCOPE_AUDIT_AND_ARCHITECTURE.md` and
`08_EXECUTION_PLAN_AND_QUALITY_GATES.md`. The project must preserve the original Tier
A, Tier B and Tier C definitions and the original M5–M16 milestone contracts. The
following bridge makes the MVP-to-v2.1 continuation explicit.

### 9.1 Post-MVP bridge — finish the deferred v2.1 M3 obligations

Before starting the full v2.1 M5 ownership milestone, complete and independently gate
the v2.1 M3 work intentionally omitted from this MVP:

- Module identity and loading; source-file resolution; `module` declarations; item
  imports, aliases and qualified paths; visibility checks; module-cycle handling.
- Explicit casts and all conversion rules required by the normative language spec.
- Restricted compile-time evaluation (CTFE), including its specified resource limits,
  cycle and trap diagnostics.
- Trait resolution and the remaining name/type/inference obligations required by
  v2.1 Tier A beyond this MVP's single-file scalar subset.
- Positive, negative, diagnostic, evaluator and lowering fixtures for these features;
  no newly accepted construct may bypass typed HIR, MIR, ownership analysis, verified
  SSA and a backend path.

This bridge restores the original v2.1 M3 coverage before the project proceeds into
full ownership work. It does not redefine or replace the normative M3 contract.

**Gate:** the complete normative M3 acceptance criteria pass, including module/import/
visibility fixtures, explicit-cast tests, restricted-CTFE limits and diagnostics,
trait-resolution fixtures, evaluator agreement and independent review of the relevant
specification-to-code/test traceability.

### 9.2 Resume the original v2.1 milestones

After the bridge gate, continue the original execution plan without collapsing its
milestones:

| Normative milestone | Required continuation |
|---|---|
| **M5 — MIR and ownership baseline** | Expand MVP MIR to places/projections and move operations; implement the definite-initialization lattice, CFG fixed point, whole-local drop flags and basic drop insertion. |
| **M6 — Borrow checker and NLL** | Implement loan provenance, thin/fat reference carriers, reference liveness, slice coercions, place overlap, bounds-check MIR, conflict checking, reborrowing and outlives constraints. |
| **M7 — Generics, traits and closures** | Implement generic templates/bounds, coherence, static method lookup, monomorphization limits, explicit closure captures and `Fn`/`FnMut`/`FnOnce` semantics with per-capture state and cleanup. |
| **M8 — Typed SSA and verifier** | Expand MVP SSA to the complete v2.1 typed instruction catalogue and verifier, including CFG, dominators, liveness, phi construction/destruction, paired fat-reference values and bounds proofs. |
| **M9 — Optimizer framework and core passes** | Add deterministic pass management, analysis invalidation, IR dumps/timing, constant folding, instruction combining, CFG simplification, SCCP, DCE and GVN/CSE. |
| **M10 — Advanced optimizer** | Add stack-slot promotion, SROA, conservative alias analysis, ADCE, loop canonicalization, LICM, induction-variable simplification and budgeted inlining, each with correctness evidence. |
| **M11 — Machine IR and initial x86-64 backend** | Implement project-owned Machine IR, verifier, instruction selection/legalization, scalar integer lowering and GNU assembly emission. LLVM remains the earlier/reference path, not the final backend. |
| **M12 — ABI, runtime and language coverage** | Complete the specified scalar/SSE2 and C ABI subset, private aggregate ABI, runtime and core library; pass the canonical ABI fixtures in both directions. |
| **M13 — Scheduling and linear-scan allocation** | Implement dependency-aware local scheduling, machine liveness/live intervals, linear scan, register constraints, spills and frame lowering. |
| **M14 — Graph-coloring allocator and backend hardening** | Implement interference graphs, coalescing, simplify/freeze/spill selection, iterative spill rewriting, deterministic block layout and branch simplification; retain both allocators. |
| **M15 — Debug information and developer tools** | Implement DWARF line tables/call-frame information, GDB source stepping, formatter, test runner, CLI diagnostics/dumps/timing and profiling workflow. |
| **M16 — Fuzzing, benchmarking and release** | Complete malformed-input fuzzing, valid-program generation, IR randomization, regression minimization, reproducible benchmarks, documentation and release feature matrix. |

The table is a navigation summary, not a replacement for the detailed normative
milestone gates. Each milestone must meet the full requirements and acceptance tests
in `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` and the corresponding subsystem specs.

### 9.3 Preserve Tier A, Tier B and Tier C

- **Tier A remains required** for the flagship: complete frontend and semantics for
  the documented language subset, CTFE and trait resolution, ownership-aware MIR and
  borrow/drop analysis, typed SSA/verifier, reference evaluator and LLVM path, core
  optimizations, initial custom x86-64 backend and required testing.
- **Tier B remains required** for the exceptional flagship release: NLL, generics,
  closures, conditional drop correctness, full SSA verification, advanced optimizer,
  hardened custom backend and allocators, ABI/runtime/core library, debug information,
  fuzzing and reproducible performance study.
- **Tier C remains stretch-only** after Tier A/B is stable: JIT/deoptimization, LTO/PGO,
  parallel/incremental compilation, second architecture, WebAssembly/GPU, self-hosting,
  dynamic trait objects, async/await, atomics/concurrency, unwinding, direct ELF writer,
  language server and package registry.

The MVP implements only a subset of Tier A. Its passing gate must never be reported as
Tier A completion or flagship completion.

### 9.4 Traceability and no-loss rule

Before the project claims v2.1 or flagship completion, maintain a requirement
traceability matrix mapping every normative requirement to its implementation,
positive/negative tests, applicable conformance fixtures, review evidence and status.
Every deferred item must have an assigned milestone and owner-visible status. No item
may disappear through renaming, refactoring, milestone compression or a change to this
file. Changes to the normative contract require explicit owner approval and a separately
reviewed specification revision.

## 10. Owner decisions

This root-level file remains a proposal until the owner explicitly changes the status
above to `APPROVED`. Approval authorizes only the listed MVP subset and automatic
progression through its milestones under root-level `AGENTS.md`. It does not authorize
scope or semantic changes. Any scope/semantic change requires further owner approval. Final MVP
acceptance remains an owner decision.

## 11. Normative references

- `spec/compiler_toolchain_spec_v2_1/00_SCOPE_AUDIT_AND_ARCHITECTURE.md`
- `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md`
- `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md`
- `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md`
- `spec/compiler_toolchain_spec_v2_1/04_X86_64_BACKEND_SPEC.md`
- `spec/compiler_toolchain_spec_v2_1/05_ABI_CONFORMANCE_FIXTURES.md`
- `spec/compiler_toolchain_spec_v2_1/10_ABI_FIXTURE_MANIFEST.json`
- `spec/compiler_toolchain_spec_v2_1/06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md`
- `spec/compiler_toolchain_spec_v2_1/07_RUNTIME_AND_STANDARD_LIBRARY.md`
- `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md`
- `spec/compiler_toolchain_spec_v2_1/09_FINAL_AUDIT_AND_DECISIONS.md`
- `spec/compiler_toolchain_spec_v2_1/11_CHANGELOG_AND_CROSS_DOCUMENT_AUDIT.md`

## 12. Owner-approved milestone amendments

### M12 owner decision — source-level expansion explicitly deferred (2026-11-29)

The owner explicitly deferred the following source-level language and semantic features
from M12: floating-point source support and canonical fixtures, non-i32 integer-width
source support and canonical fixtures, `extern "C"` source support, `unsafe` source
support, and bundled modules and their canonical language-side fixtures.

M12 must remain inside the frozen source subset in §3. The deferred items are future
work only; no milestone number or scope is assigned by this amendment, and they must
not be implemented or counted as M12 acceptance criteria without a separate owner
decision. Existing M12 backend/runtime implementation and evidence are preserved.
No applicable in-scope acceptance criterion or independent review gate is waived.

This decision was reaffirmed by owner message `m07911`; no deferred feature is implemented or counted as M12 acceptance.

### M13 owner decision — deferred source-level capabilities taken up (2026-11-29)

Owner message `m08061` explicitly authorizes M13 to take up the capabilities deferred by `m07085`/`m07911`: floating-point source support, additional integer widths and non-i32 scalars, source-level `extern "C"`, source-level `unsafe`, bundled modules and canonical language-side source/library fixtures. This is an M13-specific scope amendment; it does not rewrite the historical meaning of `m07911` and does not reopen M12.

The authorized M13 source subset is the exact list in §3's “M13 owner-approved source-level extension”. M13 retains its normative gate for dependency-aware local scheduling, machine liveness/live intervals, linear scan, fixed-register constraints, spills and frame lowering, with schedule on/off agreement and high-pressure/call/loop plus ABI/stack-alignment fixtures. No unrelated restriction is relaxed, the normative specification files are not amended, and no M14+ capability is authorized by this M13 decision.

### M14 owner decision — M14 authorized, M13 source subset frozen (2026-11-30)

Owner message `m12851` explicitly authorizes M14, subject to the existing M14 definition in §9.2 and its normative gate. This M14 decision supersedes the historical “no M14+ capability is authorized” sentence above only for M14; it does not rewrite the M13 decision, reopen M13, or authorize M15+.

M14 may inspect, analyse dependencies and plan immediately. Implementation may proceed because M13 already has independent PASS evidence under D13 (`reports/m13/reviewer-round2.txt`, `reports/m13/reviewer-round3.txt`) and accepted commits; the owner statement that M13 review is pending is recorded but no M13 gate, criterion or acceptance record is changed. The M13 source subset remains frozen; M14 must not add source-language constructs, semantics or fixtures beyond earlier accepted scope without a separate owner decision.

The M14 independent reviewer route is D11's alternative route extended to M14 only: OpenCode Go provider, `opencode-go/beam-free` (Reflection Beam), strongest available supported reasoning, fresh context, read-only repository access, independent of the implementer. The actual reasoning configuration used must be recorded at dispatch. Acceptance and independence standards are unchanged. This extension does not alter the M13 reviewer assignment or authorize any later milestone.

### M15 owner decision — M15 authorized (2026-11-30)

Owner message `m13545` explicitly authorizes M15, subject to the existing M15 definition in §9.2 and its normative gate. M1–M14 remain accepted and are not reopened; the M13 source subset and all earlier accepted scope decisions remain frozen. M15 uses `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:106-110` and the relevant CLI, IR, backend and final-audit clauses. No M16 capability is authorized by this decision.


### M15 owner decision — bounded scope and environment substitutes (2026-11-30)

Owner message `m14065` amends M15 acceptance within this milestone only. The original normative gate still requires live GDB source stepping/stack traces and usable `perf` output; because this environment has no GDB/perf, `perf_event_paranoid=2` and no sudo, those original requirements are recorded as ENVIRONMENT_BLOCKED, not passed. Authorized substitutes are static verification of emitted line tables and DWARF CFI, source/function/code correspondence and structural consistency, plus documented profiling commands/prerequisites/reproducible instructions. No normative spec file is changed to equate substitutes with the original gate. M15 includes only the tooling/CLI explicitly named in §9.2; full spec 06 §2–§3 is not authorized by reference. `reports/m15/OWNER_BLOCKER.md` records the resolution.


The owner explicitly approved option 1: M7 is delivered at the typed-model engine
boundary, consistent with the accepted M5 and M6 synthetic-MIR evidence model. This is
an explicit, owner-approved scope amendment, not a claim that the normative v2.1
source-level M7 surface is complete.

Within this approved boundary M7 must preserve the normative semantics for generic
templates and per-parameter bounds, coherence/orphan rules, inherent and trait method
resolution, monomorphization cycle/depth/instance/code-size limits, validated
Copy/Drop treatment, explicit closure captures, Fn/FnMut/FnOnce capability inference,
per-capture state, move-once behavior and reverse-order residual cleanup. Those
semantics are exercised through typed program models and synthetic fixtures.

Source-frontend integration for generic, trait, impl and closure syntax is explicitly
deferred; the frontend continues to accept only the existing scalar subset. The deferred
source-level work, its normative references and its evidence gap are recorded in
`reports/m7/TRACEABILITY.md`. No reviewer or implementer may describe M7 as complete at
the source-language or v2.1 level. The normative specification files remain unchanged
and read-only.

This amendment does not authorize M8 or any later milestone.

### 2026-11-18 — M8 typed-SSA engine and verifier boundary

The owner explicitly approved the complete typed-SSA engine and verifier at the
IR/model boundary. Source-frontend expansion is not part of M8: no new source syntax or
semantic feature is authorized. The existing source-to-SSA pipeline remains wired to
the project-owned SSA implementation and verifier for every currently accepted source
construct; the driver constructs a typed projection of that SSA and verifies it with
`langc::typed_ssa::verify`, so the typed engine is not a disconnected parallel path.
Instruction families not expressible through the current frontend are covered by
synthetic typed-IR fixtures.

Within this boundary M8 preserves the normative CFG, dominance, liveness, phi
construction/destruction, fat-reference pairing, bounds-proof, guard and complete
verifier requirements of `03_IR_AND_OPTIMIZATION_SPEC.md` and the M8 gate. Broader
source-language integration of the full opcode catalogue remains deferred and traceable
in `reports/m8/TRACEABILITY.md`; M8 must not be described as source-language or v2.1
completion. Normative specification files remain unchanged and read-only.

This amendment authorizes M8 only; it does not authorize M9 or later milestones.

### Post-M16 owner decision — language expansion programme (2026-12-01)

Owner explicitly authorizes the post-M16 expansion programme: structs, enums, arrays, slices, strings, traits, generics, closures, source-level loops, and a full ownership/borrowing checker, plus extensive fuzzing, benchmarking, additional optimizations and complete documentation. M1–M16 remain closed and are not reopened; their historical deferrals are preserved. The normative specification files remain read-only. This programme is delivered as new milestones M17+ in dependency order; see `reports/post-m16/ROADMAP.md` and `research/DECISION_LOG.md` (D17).

### M8 owner amendment — enum proofs and SSA renaming (2026-11-19)
- `enum.payload` returns a typed pointer to the declared non-unit payload; unit payloads produce no SSA value.
- Variant proofs are checked against a dominating matching `enum.make`, an `enum.tag` comparison, and the successful edge; forged/mismatched/non-dominating proofs and aliasing/unknown-call mutations invalidate them.
- Typed SSA exposes explicit definition-site/edge metadata and an in-place `renameValues` API that rewrites instructions, terminators, edge-indexed phi inputs and debug references, then runs the verifier.

### M17 owner decision — M17 closure: loops, mutable bindings, logical operators (2026-12-02)

Owner authorization `m00224` closes M17 as the §3 subset plus:

- `while` expressions, `break` and `continue`. `break`/`continue` outside a loop is `E0503`; a loop expression's type is `unit`. `while` conditions must be `bool`. `continue` inside a `while` re-tests the condition from scratch.
- Mutable local bindings `let mut IDENT [: type] = expression;` and assignment expressions `place = expression;`. Assigning to a non-`mut` local is `E0409`. Parameters remain immutable unless declared `mut`.
- C-style `for (init; condition; step) { ... }` loops, where `init` and `step` are a `let`/assignment/unit-returning call statement. `condition` must be `bool`. `continue` inside a `for` body runs `step` before re-testing `condition`; `break` skips `step` and leaves the loop. `for` is a first-class AST/HIR node with a MIR latch block, not a `while` desugar.
- Short-circuit logical operators `&&` and `||` on `bool` operands, with v2.1 precedence and left-to-right evaluation; the right operand is not evaluated when the left operand decides the result.
- Block-like expressions (`if`, `while`, `for`, `unsafe { ... }`, bare blocks) used as statements do not require a trailing `;`.

Still excluded and unchanged: unary `!` on `bool`, `loop` expressions, labelled or nested-function control flow, `match`, `var` bindings, structs, enums, arrays, slices, strings, traits, generics, closures, and every other §3/§5 exclusion.

M17 acceptance requires the six build configurations, the M17 cross-backend parity corpus (`tests/parity/m17`), the corrected M2 negative goldens (`unsupported_loop.lang`, `var_binding.lang`, `struct_decl.lang`) and an independent reviewer verdict. See `reports/m17/` and `research/DECISION_LOG.md` (D18).

### M18 owner decision — structs and enums (2026-12-06)

Owner authorization `m00885` continues the D17 programme with M18: nominal `struct` and `enum`
declarations, construction, field access and minimal pattern matching.

- Declarations: `struct Name { field: type, ... }` and `enum Name { Variant, Variant(type), ... }`
  at module top level, `pub` accepted. Fields and variants must have unique names (`E0202`).
  A field or variant type that is not a declared aggregate or a scalar is `E0201` when unknown.
- Types: a declared aggregate name is usable as a local type annotation. Aggregate values are
  copied by value on binding and assignment.
- Construction: struct literals `Name { field: expression, ... }` require every field exactly once
  (missing or unknown field is `E0201`, wrong field type is `E0301`); enum values are built with
  `Enum::Variant` (no payload) or `Enum::Variant(expression)` (one payload). A payload supplied for
  a payload-less variant, or omitted for a payload-carrying variant, is `E0201`.
- Access: `place.field` reads a scalar field; `place.field = expression;` and nested field
  assignment write one. Reading a whole aggregate, or a sub-aggregate, outside a `let` initializer
  or assignment target is `E0701`.
- Pattern matching: `match scrutinee { pattern => block-or-unit-expression, ... }` over an enum, a
  `bool` or an integer. Patterns are `_`, `true`/`false`, integer literals and `Enum::Variant`
  (optionally `(binding)` to name the payload). Non-exhaustive matches are `E0501`; duplicate or
  unreachable arms, including arms after `_`, are `E0502`; a payload binding on a payload-less
  variant is `E0201`; a variant from another enum is `E0301`. Match arms must evaluate to `unit`
  in this milestone (`E0701`); the match expression is `unit`.
- Implementation boundary: aggregates are flattened during analysis into one scalar local per
  leaf, so HIR, MIR, SSA and both backends remain scalar; aggregate layout is one contiguous slot
  per leaf in declaration order.

Still excluded and unchanged: aggregate function parameters and results (the ABI work is deferred),
enum payloads of aggregate type, pointers/references to aggregates, generic or recursive
aggregates by value, cross-module aggregate references, `impl` blocks, `Drop`, `match` on a
struct, direct field access on an enum without matching, `if let`/`while let`, OR/guard/range/
nested patterns, and every M17 exclusion that remains (`!` on `bool`, `loop`, `var`).

M18 acceptance requires the six build configurations, the M18 cross-backend parity corpus
(`tests/parity/m18`), the extended M2 negative goldens and an independent reviewer verdict. See
`reports/m18/` and `research/DECISION_LOG.md` (D19).

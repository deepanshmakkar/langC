> **SUPERSEDED:** The owner-approved MVP boundary is root `SCOPE.md` (approved
> 2026-11-13). This file is retained for history and is not authoritative.

# langc Executable MVP Scope

**Status: ARCHIVED — superseded by root `SCOPE.md`; not authoritative.**

## 1. Objective

Deliver a small but genuine source-to-executable vertical slice. This is an MVP
checkpoint, not a replacement for or reduction of the v2.1 flagship specification.
All excluded features are deferred; they remain part of the long-term contract.
Time pressure does not waive correctness or review gates.

## 2. Target

- C++20 compiler and hosted runtime shim.
- `x86_64-unknown-linux-gnu`, ELF64, x86-64-v1.
- LLVM is the first executable/reference backend only. Project-owned frontend,
  typed HIR, MIR, SSA and validation stages remain mandatory.

## 3. Accepted source-language subset

One source file and one root compilation unit. No module declarations or imports.

- Function definitions with explicitly typed parameters and result types.
- Direct calls to statically named functions defined in the same source file.
- Types: `i32`, `bool` and `unit` only.
- Integer and boolean literals; local names and parenthesized expressions.
- Immutable `let` bindings with an optional explicit `i32` or `bool` annotation.
- Unary integer negation.
- Checked `i32` arithmetic: `+`, `-`, `*`, `/`, `%`.
- `i32` equality and ordered comparisons; `bool` equality/inequality.
- `if` / `else` expressions with a `bool` condition and compatible branch types.
- Blocks, block tail expressions and explicit `return` statements. A block's final
  expression without a semicolon is its value; a block without a tail expression has
  type `unit`. An `if`/`else` expression takes its value from its selected branch.
- Function calls and operands evaluate left-to-right, as required by the language spec.
- Executable entry point: root-level, safe, non-generic `fn main()` with no parameters
  and result `i32` or `unit`, exactly as specified in Language Spec §16.

All accepted syntax and semantics must be a strict subset of the normative v2.1
language specification. The implementer must not invent alternative semantics.

## 4. Required integer behaviour

- `i32` addition, subtraction and multiplication trap on signed overflow.
- Division and remainder trap on division by zero and `i32::MIN / -1`.
- Signed division truncates toward zero; remainder follows the dividend sign.
- Literal range handling and the directly-negated signed-minimum exception follow
  Language Spec §§2.3 and 10.1.
- Evaluation order and `if` expression typing follow Language Spec §§5 and 9.
- Block tail-expression and unit-result behaviour follow Language Spec §3.

## 5. Explicit MVP exclusions

Reject these explicitly; never parse-and-ignore, silently approximate or generate
code for them:

- Multiple files, modules, imports and visibility resolution across modules.
- `var`, reassignment, mutable bindings and mutable parameters.
- Loops, `break`, `continue` and `match`.
- Floats, chars, strings and integer types other than `i32`.
- Tuples, arrays, structs, enums, pointers and references.
- Move-bearing values, borrowing, lifetimes, NLL and user-defined `Drop`.
- Generics, traits, closures and function pointers.
- Constants/CTFE, attributes, macros and FFI.
- A custom optimizer or custom x86-64 backend.
- Full standard library, debugger information and package manager.

Use the specification's unsupported-feature diagnostic category/code where
applicable. Error or unsupported nodes must never reach code generation.

## 6. Mandatory compiler pipeline

Stage M2:

`Source Manager/Spans → Lexer → Parser → AST → Human Diagnostics`

Stage M3:

`AST → Name Resolution → Type Checking → Typed HIR → Reference Evaluator`

Stage M4 executable path:

`Typed HIR → Minimal MIR → Move/Initialization Analysis → Explicit No-op
Borrow/Drop Stages for this subset → Project-owned Typed SSA + Verifier → LLVM IR
→ System Linker → Linux ELF executable`

No AST-to-LLVM shortcut. No stage may be bypassed because the MVP excludes a
feature. MIR, SSA and verification must be real project-owned representations and
passes, not wrappers around LLVM IR.

## 7. Required CLI outcomes

- `langc check <file>`
- `langc build <file>` producing a Linux executable.
- `langc run <file>`
- `langc build <file> --emit=llvm-ir` producing LLVM IR.

Unsupported or invalid command combinations must fail explicitly.

## 8. Milestones and acceptance

### M1 — Build and repository foundation

CMake/Ninja C++20 compiler skeleton, C++20 runtime target, CI/build configuration,
formatting, sanitizer configurations, stable IDs, typed error/result infrastructure
and test harness. Clean documented Linux Debug, Release, ASan and UBSan builds. The
M1 starter implementation is not considered passed until the M1 CI/build/test gates
have actually been run and their evidence recorded.

### M2 — Vertical-slice frontend

Source manager/spans, lexer, parser, AST and human diagnostics for the accepted
subset. Positive, negative and golden tests; recoverable syntax errors; no codegen
from error nodes.

### M3 — Names, types, HIR and reference evaluator

Name resolution, type checking, local inference restricted to the accepted subset,
typed HIR and tree-walking reference evaluator. Check expected values and traps.

### M4 — First executable through LLVM

Implement the mandatory MIR, move/init analysis and explicit no-op borrow/drop
stages, project SSA and verifier, LLVM IR lowering, runtime linking and CLI. Compare
reference-evaluator results/traps with compiled execution on the same test corpus.

A milestone passes only when its specified tests/build gates pass and the independent
reviewer returns `PASS` on the resulting diff and saved evidence. Follow the automatic
implementer/reviewer loop in `AGENTS.md` until `PASS` or a genuine owner blocker.

## 9. Owner decisions

This file is a proposal until the owner explicitly changes the status above to
`APPROVED`. Approval authorizes only the listed subset and milestone progression.
Scope or semantic changes require further owner approval. Final MVP acceptance
remains an owner decision.

## 10. Normative references

- `spec/compiler_toolchain_spec_v2_1/00_SCOPE_AUDIT_AND_ARCHITECTURE.md`
- `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md`
- `spec/compiler_toolchain_spec_v2_1/02_OWNERSHIP_AND_BORROW_CHECKER.md`
- `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md`
- `spec/compiler_toolchain_spec_v2_1/06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md`
- `spec/compiler_toolchain_spec_v2_1/07_RUNTIME_AND_STANDARD_LIBRARY.md`
- `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md`

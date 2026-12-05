# Compiler / Toolchain Specification Package v2.1

**Language version:** 1.0 (frozen bounded subset). **Design status:** Normative specification package v2.1. **Implementation status:** Not implemented; all test/ABI/benchmark execution remains pending.

A C++20 compiler for a new statically typed systems language targeting Linux x86-64/ELF64/x86-64-v1. It owns its frontend, typed HIR/MIR/SSA, ownership and borrow analysis, verifier, optimizer, Machine IR and custom native x86-64 backend. The runtime shim is also C++20 and exports a stable `extern "C"` ABI. The final hosted link uses the system `c++` driver; C ABI fixtures compile their harness with `cc` and link with `c++`. LLVM is an early/reference backend only.

## Reading order

1. `00_SCOPE_AUDIT_AND_ARCHITECTURE.md` — scope, pipeline and repository architecture.
2. `09_FINAL_AUDIT_AND_DECISIONS.md` — cross-document audit, exclusions and frozen decisions.
3. `01_LANGUAGE_SPEC.md` — lexical contract, EBNF grammar, language semantics, casts and entry point.
4. `02_OWNERSHIP_AND_BORROW_CHECKER.md` — move, initialization, NLL, reborrow and drop algorithms.
5. `03_IR_AND_OPTIMIZATION_SPEC.md` — typed SSA opcodes, verifier, analyses and pass contracts.
6. `04_X86_64_BACKEND_SPEC.md` — Machine IR, instruction selection, scheduler, block layout and allocators.
7. `05_ABI_CONFORMANCE_FIXTURES.md` and `10_ABI_FIXTURE_MANIFEST.json` — ABI claims and executable fixture plan.
8. `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md` — driver, diagnostics, formatter and test runner.
9. `07_RUNTIME_AND_STANDARD_LIBRARY.md` — C++20 runtime shim and core library boundary.
10. `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` — milestones and release gates.
11. `11_CHANGELOG_AND_CROSS_DOCUMENT_AUDIT.md` — revision delta and audit notes.
12. `SHA256SUMS.txt` — integrity hashes for the package files.

## v2.1 corrective freeze

v2.1 closes the unsafe-context, fat-reference, string/slice/indexing, module/import, closure-environment drop-state, return-annotation, formatter-trivia and tuple-index contracts. For stack arguments, INTEGER/SSE register assignment is in source order; the callee-visible memory-assigned subsequence is in source/lowered-parameter order at increasing addresses, with the first memory-assigned argument at `[rsp+8]`. The ABI conceptual push order is right-to-left, but the compiler reserves the complete outgoing area and may populate slots in any order; alignment padding is at the high-address end. The package errata also align source pointer casts with IR operations, make `--module-root` an explicit CLI option, and place `AllocError`/`IoError` in their public `alloc`/`io` modules while keeping `Allocator` internal. Fat-reference descriptors carry only pointer/length at runtime; borrow carrier/region/loan state is compiler metadata. Bounds proofs bind to exact base/index/length operands and do not create runtime provenance values. ABI-L18–L20 extend the private-language fixture matrix. The canonical full-distribution ZIP contains the complete ABI manifest and checksum file; a complete extraction must contain both at the package root. The separate errata bundle contains only the files corrected after the v2.1 audit and is intended to be overlaid on the complete v2.1 package, not used as a standalone replacement. The full package contains 12 Markdown documents plus the JSON fixture manifest and checksum file. All 35 ABI fixtures remain specifications until implemented and executed.

## Fixed technical direction

- Compiler and hosted runtime shim: C++20; runtime exports `extern "C"` symbols.
- Custom typed frontend/IR/optimizer and custom native x86-64 backend.
- Linux `x86_64-unknown-linux-gnu`, ELF64, x86-64-v1/SSE2 baseline.
- Private aggregate/fat-reference descriptor ABI plus limited scalar/pointer System V AMD64 C ABI.
- Correctness, fuzzing, executable ABI fixtures and reproducible benchmarks are release gates.

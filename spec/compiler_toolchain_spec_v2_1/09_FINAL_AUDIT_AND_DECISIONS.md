# Final Audit and Frozen Decisions — Specification v2.1

**Design status:** Normative specification package v2.1 for the bounded language v1.0/compiler subset. **Implementation status:** No compiler implementation or executed conformance results are included in this package.

## 1. Closed contract matrix

| Contract | Normative files | Frozen outcome |
|---|---|---|
| Grammar, types, patterns, conversions and entry point | `01_LANGUAGE_SPEC.md` | Layered EBNF, lexical/trivia stream, precedence, inference/return annotations, pattern ownership/exhaustiveness, explicit casts, restricted CTFE/constant identity, string/slice/indexing/unsafe semantics, module/import resolution, array evaluation, empty-struct layout, root `main` and process-status mapping |
| Moves, borrow and lifetimes | `02_OWNERSHIP_AND_BORROW_CHECKER.md` | Powerset initialization, one logical drop flag per ordinary `needs_drop` local, closure per-capture state/flags, parameter initialization, match transfer, thin/fat reference carriers, NLL, region constraints, reborrow suspension and drop elaboration |
| SSA and optimizer | `03_IR_AND_OPTIMIZATION_SPEC.md` | Typed instruction/signature catalogue, explicit fat-reference bundles/descriptors, bounds-proof protocol, checked-result guard protocol, terminators, verifier, effects, pass API, algorithms and test obligations |
| Native backend | `04_X86_64_BACKEND_SPEC.md` | Machine operand algebra, fat-reference GPR bundles, opcode descriptors/pseudos, condition codes, selection/legalization, local scheduler, block layout/branch optimization, allocators, spills, private descriptor ABI and frame rules |
| ABI | `05_ABI_CONFORMANCE_FIXTURES.md`, `10_ABI_FIXTURE_MANIFEST.json` | Scalar C subset, private aggregate/fat-reference descriptor convention, bidirectional C fixtures, private ABI fixtures and process-entry wrapper boundary |
| CLI/diagnostics | `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md` | Commands, option validity, exit codes, stable diagnostics, JSON, formatter/test runner and fixed resource-limit codes |
| Runtime/library | `07_RUNTIME_AND_STANDARD_LIBRARY.md` | C++20 runtime shim with C linkage, allocation/I/O, `Option`/`Result`, `String`/`Vec`/`File` ownership behavior |
| Delivery/validation | `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` | Milestones, CI, fuzzing, correctness, ABI gates, reproducible benchmark protocol and demo acceptance |
| Repository layout and scope | `00_SCOPE_AUDIT_AND_ARCHITECTURE.md` | Explicit module boundaries and repository/test/fuzz/benchmark structure |

## 2. v1.9 → v2.0 cross-document corrections retained

1. Added the missing normative language-level entry contract: exactly one root-module `fn main() -> unit` or `fn main() -> i32`, no arguments, no generics, safe and non-extern. The CLI and backend wrapper now refer to the same contract. Object/assembly/IR emission does not require or synthesize a process wrapper; test mode supplies its own dispatcher.
2. Replaced the incorrect blanket “match temporary is moved” rule. Copy payloads are copied; non-Copy payloads transfer only from non-`Drop` enums; wildcard and unit payload patterns retain the enum temporary; user-`Drop` enums cannot expose payloads and are destroyed exactly once after the arm expression.
3. Unified drop flags: one logical flag per local with `needs_drop(T)`, initialized false at storage-live and true at function entry for owned parameters. Physical flag elimination is allowed only with proof at every reachable use/destruction site.
4. Made source conversion semantics explicit for integer, FP, character, function-item and raw-pointer casts: safe reference-to-raw exposure, safe `*mut T` to `*const T` weakening, unsafe pointee/qualifier reinterpretation, `usize`/pointer address-bit conversion and prohibited raw-pointer-to-reference/function-pointer conversions. The IR pointer-conversion opcodes have matching source rules.
5. Aligned ownership diagnostics with CLI codes `E0401`–`E0409`; `E0504` is used for invalid enum-pattern payload extraction. Added `E0604` for a missing/invalid hosted entry function. Removed the conflicting private `E2xxx` family.
6. Moved compile-time evaluation/monomorphization limits to `E0703`, source/token limits to `E0704`, and diagnostic caps to `E0705`. `E0801` remains child execution timeout; other `E08xx` codes are reserved. Limits are hard-coded for v1 because no configuration-file interface is specified.
7. Corrected the monomorphization cross-reference from Language Spec §8 to §13 and completed the checked-operation trap example so all declared guard kinds remain covered.
8. Added a deterministic machine block-layout/fall-through/branch-simplification contract and tests, preserving the original project requirement for basic-block layout and branch optimization.
9. Restored the explicit repository architecture: separate frontend/IR/backend modules, unit/integration/golden/property/differential/regression tests, fuzz targets, examples, tools, and raw benchmark results.
10. Corrected ABI fixture ordering and renamed ABI-L12 to “closure-call aggregate result” to avoid implying that closures may be returned as values.
11. Reclassified private `unit`-parameter erasure as `ABI-L00` rather than a System V C ABI fixture.
12. Made machine `Cond` inversion a closed, involutive mapping used by block layout.
13. Aligned language and ownership documents on match-binding/scrutinee drop order, the sole match-payload move exception and user-`Drop` enum destruction.
14. Defined non-capturing closure `Copy` status and clarified compiler-internal immutable MIR storage roots.

## 3. v2.0 → v2.1 corrective changes

1. Defined one explicit unsafe-context model: unsafe calls and operations require `unsafe { ... }`; `unsafe fn` marks call sites but does not implicitly authorize unsafe operations in its own body. Direct and block-form foreign imports are always unsafe to call. Added stable CLI diagnostic `E0410`.
2. Defined the complete fat-reference data model for `&str`, `&[T]` and `&mut [T]`: a logical pair of data pointer and `usize` length sharing one carrier/region, fixed descriptor layout (16 bytes/8-byte alignment), array-to-slice unsizing, string-literal storage, bounds checking, indexing restrictions, SSA pair/phi representation, Machine IR bundle and private ABI pointer-to-descriptor passing/`sret` return.
3. Defined string literal type and storage semantics: `&'static str`, immutable UTF-8 `.rodata`, byte length, no trailing-NUL promise and no source-visible storage identity.
4. Closed safe indexing semantics: arrays and slice references only; `usize` index; base-before-index single evaluation; bounds guard before address formation; Copy reads copy; non-Copy element extraction is rejected as a partial move; `str`, `String`, `Vec<T>` and raw pointers are not directly indexable.
5. Defined module identity, on-demand module loading, module-root-only file resolution, exact header/path agreement, item-only imports, longest module-prefix resolution, aliases, visibility, qualified names and cycles.
6. Defined closure environment field states and per-capture drop flags for `FnOnce` moves. The exception is compiler-generated only; ordinary source aggregates retain the no-partial-move rule.
7. Resolved omitted return annotations: public/body-defined interface functions require explicit results; private non-recursive body definitions may infer; foreign C declarations default to `unit`/C `void`; `Drop::drop` has its specified special implicit unit result.
8. Resolved the lexer/formatter contradiction by retaining comments as lossless trivia while excluding them from parser-facing tokens; added deterministic leading/trailing attachment rules. Reconciled tuple-index grammar with the lexer's ordinary `INTEGER` token.
9. Recovered `10_ABI_FIXTURE_MANIFEST.json` into the extracted distribution and added ABI-L18–L20 for fat-reference argument/return descriptors, descriptor merge/load/store and array-to-slice/empty-slice behavior. All are still unimplemented fixtures, not claimed test results.
10. Updated the execution plan, release gates, README, changelog, manifest version and checksums together.
11. Closed descriptor metadata behavior across typed storage, load/store, CFG joins, unknown aliasing writes, closure environments, calls and returns; runtime descriptor bytes remain exactly two words.
12. Defined `&str` data-pointer type as `ptr<u8,const>`, distinct from element-typed `&[T]`/`&mut [T]` descriptors.
13. Defined shared-reference copy as a fresh carrier with the same possible loan set, exclusive-reference move as carrier transfer, reborrow as a child loan, and compatible CFG joins as a fresh merged carrier.
14. Bound `BoundsProofId` to the exact base-provenance token and exact index/length SSA operands; clarified that provenance is verifier-only and the backend compares full-width index/length values.
15. Defined trait-implementation method-set and signature matching, including receiver form and `unsafe` qualification.
16. Corrected the stack-argument contract for both the supported System V C subset and private language ABI: the callee-visible memory-assigned subsequence is in source/lowered-parameter order at increasing addresses, so the first memory-assigned argument is at `[callee_rsp+8]`; the psABI describes a conceptual right-to-left push order, but an implementation that reserves the complete outgoing area may populate its slots in any order; alignment padding is at the high-address end.

## 4. Scope exclusions (intentional, not unresolved)

- No C by-value aggregate ABI, C variadics, `long double`, C++ exceptions/unwinding, external data symbols, C function-pointer interop or TLS.
- No general partial moves except the specified whole active-payload transfer in enum match; no borrow-capturing closures; no references in user aggregate fields; no async, atomics, language threads, exceptions or destructor execution during panic.
- No dynamic trait objects, associated types, specialization, const generics, macros, inline assembly, `for`, match guards, nested/OR/range/struct patterns.
- No AVX/AVX2/AVX-512, x87, SIMD language types, second architecture, direct ELF writer, JIT, LTO, PGO, self-hosting, LSP or package registry in the flagship release.
- The borrow checker is a bounded NLL checker for the language rules here; it does not claim Rust/Polonius equivalence or automatically make unsafe pointer code sound.
- No user configuration-file format, dynamic resource-limit overrides, top-level function overloading, `const fn`, or arbitrary environment-based semantic changes in v1.

## 5. Release-environment pins

Record exact versions/identifiers for LLVM (reference backend), GCC, Clang, GNU assembler/linker/binutils, C++ compiler, C compiler for ABI harnesses, libc, the maintained x86-64 psABI revision and reviewed PDF checksum, Intel/AMD ISA manual revisions, CPU model/features, kernel and benchmark environment. These are release-environment pins, not unresolved language semantics. The maintained x86-64 psABI source repository is the ABI authority: https://gitlab.com/x86-psABIs/x86-64-ABI .

## 6. Truthful completion standard

“Frozen” means the specification and acceptance requirements have been written. It does not mean the compiler exists, tests pass, ABI conformance is demonstrated, the project is production-ready or performance beats GCC/Clang. Those claims require implementation and recorded executable evidence. A feature is flagship-complete only when its normative contract, implementation, positive/negative tests, verifier coverage where applicable, differential tests and release evidence all exist.

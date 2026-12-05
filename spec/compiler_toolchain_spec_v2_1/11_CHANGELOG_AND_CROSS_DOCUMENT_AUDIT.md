# Changelog and Cross-Document Audit — Package v2.1

## Revision identity

- Specification package: **2.1**.
- Source-language contract: **1.0**, bounded and frozen for the flagship subset.
- Supersedes: package **2.0** (which superseded 1.9).
- Implementation status: specification only; compiler implementation and all execution results remain pending.
- Target: `x86_64-unknown-linux-gnu`, ELF64, x86-64-v1.

## Audit basis

The v2.1 package is a corrective pass over the v2.0 package. The v2.0 ZIP archive integrity and internal SHA-256 entries were checked. v2.1 then reconciles the language, ownership, IR, backend, ABI, CLI, runtime and execution-plan contracts, regenerates the ABI manifest and SHA-256 list, and packages the same complete file inventory in both the extracted directory and ZIP archive.

## v1.9 → v2.0 corrections retained

| Area | v1.9 finding | v2.0 disposition |
|---|---|---|
| Source entry | CLI and backend referred to a language-level `main` signature absent from the language spec | Added normative Language Spec §16 and aligned CLI/backend wrapper rules |
| Match ownership | A blanket move/suppress-drop rule mishandled wildcard/unit patterns and Copy payloads | Made copy/move/retention/destruction conditional on payload type and user Drop |
| Drop flags | One section required all `needs_drop` locals; another required only path-dependent locals | One logical flag per `needs_drop` local; physical elimination requires proof |
| User Drop | Signature was described but implementation/callability constraints were not closed | Froze `impl Drop for T`, receiver/signature, uniqueness, non-callability and no-move/no-recursion constraints |
| Casts | IR had character/function-address operations without a complete source cast contract | Added integer/FP/char/function-item cast rules |
| Borrow diagnostics | Ownership doc used a private `E2xxx` family conflicting with CLI codes | Unified on `E0401`–`E0409`; pattern payload errors use `E0504` |
| Resource limits | Compile-time limits were placed in runtime error range; source limits had no dedicated assignment | Added `E0703`, `E0704`, `E0705`; retained `E0801` for child timeout |
| Configuration | Plan mentioned configurable limits but no config format/CLI option existed | v1 limits are fixed; user config is deferred |
| Cross-reference | Monomorphization pointed to Language Spec §8 (lifetimes) | Corrected to §13 (functions, closures and generics) |
| Backend branch behavior | Initial project scope's block layout/branch optimization was not explicit | Added deterministic machine block layout and branch simplification contract |
| Repository layout | Initial architecture's module/test/fuzz/benchmark tree was lost in later spec package | Restored an explicit architecture tree in the scope document |
| ABI fixture list | L17 preceded L16; L12 label could imply closure value return | Ordered L16/L17 and clarified L12 wording |
| Diagnostics | Immutable assignment and missing hosted entry had no dedicated stable codes | Added `E0409` and `E0604` |
| Drop implementation | Indirect destructor recursion was described as statically forbidden | Limited static rejection to direct destructor invocation; indirect recursion is runtime recursion |
| Diagnostic cap | “100 diagnostics” did not reserve space for the cap notification | Final `E0705` sentinel occupies record 100 |
| Entry modes | Wrapper omission was not enumerated across all emit kinds | Specified all non-executable emit modes explicitly |
| Match/drop consistency | General partial-move summary, match temporary order and enum `Drop` wording could be read inconsistently | Explicitly isolated the sole whole-payload match transfer; fixed binding/temp order and user-`Drop` enum sequencing |
| Closure copyability | Non-capturing closure copy status was implicit | Declared only non-capturing closures `Copy`; capturing closures remain non-`Copy` |
| Branch inversion | Layout required predicate inversion without a closed mapping | Defined the complete `Cond` enum and involutive inverse table |
| ABI fixture classification | Private `unit` argument erasure appeared in the scalar C ABI table | Reclassified as private-language ABI fixture `ABI-L00` in prose and manifest |
| CLI output | `-o` did not clearly define behavior for textual dumps | Defined `-o` redirection and stdout default |
| Constant evaluation | Constant-item identity, permitted evaluator operations and trap/cycle handling were not fully explicit across language/CLI/plan | Defined Language Spec §5.5, stable `E0305`, hard `E0703` budgets and restricted `check` behavior |
| Array construction | List/repeat evaluation order and the `N == 0` repeat case were unspecified | Defined left-to-right list evaluation and exactly-once repeat evaluation with `Copy` requirement; added observable tests |
| Empty struct layout | Zero-sized non-`unit` struct layout/addressability was not explicit | Defined size 0/alignment 1, non-null aligned but not necessarily unique address tokens, no byte accesses and rejection of empty `repr(C)` |
| Name declarations | Top-level function overloading and `const fn` availability were implicit | Rejected overloads with `E0202`; explicitly deferred `const fn` |

## v2.0 → v2.1 corrective changes

| Area | v2.0 finding | v2.1 disposition |
|---|---|---|
| Unsafe semantics | `unsafe` was named but no complete call/body context model or diagnostic existed | Unsafe operations and unsafe/foreign calls require explicit blocks; `unsafe fn` bodies do not implicitly authorize operations; added `E0410` |
| Fat references | `&str`/`&[T]` were 16-byte language values, but SSA and Machine IR lacked an explicit paired representation and memory/call lowering | Added `FatRefValue` pointer/length bundle, fresh carriers on shared copy/compatible join, exclusive transfer/reborrow rules, paired phis, compiler-side descriptor metadata state, exact call/return carrier mapping, closure-environment metadata preservation, descriptor load/store, `&str` `ptr<u8,const>` representation, slice/string construction, verifier-only bounds provenance and private-ABI descriptor/sret lowering |
| Strings | Literal type/static storage/NUL/length behavior was incomplete | `&'static str`, immutable UTF-8 `.rodata`, byte length, no trailing-NUL promise, no literal identity guarantee |
| Indexing | Bounds checking was required but index type, base set, evaluation order, result-place and non-Copy behavior were unspecified | Arrays/slice references only, `usize`, base-before-index once, guard-before-address, Copy reads, non-Copy extraction rejected, other bases excluded |
| Modules/imports | `use` could be read as importing either a module or an item; module path/file resolution was underspecified | Module file identity/path, item-only imports, longest module-prefix lookup, alias/visibility/qualified-name rules and cycles are normative |
| Closure destruction | `FnOnce` could move captures, but one whole-local drop flag could not represent partially consumed generated environments | Compiler-generated environments use per-capture initialization/move/drop states; normal user aggregates still cannot be partially moved |
| Return annotations | Omitted `->` behavior differed between public interfaces, private bodies and foreign declarations | Defined explicit interface annotations, restricted private inference, foreign C `void`→`unit` default and built-in `Drop::drop` exception |
| Formatter | Lexer-discarded comments contradicted preservation requirement | Lossless trivia stream; deterministic leading/trailing attachment; formatter preserves content/order |
| Tuple fields | Grammar expected digit characters while lexer emitted `INTEGER` | Parser consumes ordinary `INTEGER` and validates unsuffixed decimal spelling |
| ABI fixtures | No fat-reference descriptor fixtures; extracted folder lacked manifest | Added ABI-L18–L20; complete manifest included in extracted directory and ZIP |

| Unsafe API surface | `unsafe` operations were described by examples but not as a closed v1 set | Enumerated unsafe calls, raw dereference/offset/reinterpretation, integer-pointer conversion and explicitly unsafe library/intrinsic calls; safe raw-pointer operations are narrowly defined |
| Trait implementation matching | Trait method implementation compatibility was not explicit | Exact method set/signature/receiver/generic-bound/unsafe-qualifier matching is required; mismatch is `E0304` |
| Module-qualified values | Imported enum types and enum-qualified variants could be confused with module paths | Resolver order now distinguishes module-qualified declaration/variant paths from imported enum-type/variant paths; enum variants must be qualified; inherent associated functions without receivers use `Type::name` |
| Reference carrier identity | Copy and CFG-join carrier identity could be read as reusing an incoming carrier | Shared copies and compatible joins create fresh destination/merged carriers; exclusive move transfers; reborrow creates child loan |
| Bounds proofs | The base token could be mistaken for a runtime operand | `BoundsProofId` is verifier-only and tied to exact base provenance plus exact index/length SSA operands; backend compares full-width index/length |
| System V/private stack arguments | Caller construction order and callee-visible address order were conflated | Register assignment remains in source order with independent INTEGER/SSE banks; the callee-visible memory-assigned subsequence is in source order at increasing addresses, with the first memory-assigned argument at `[callee_rsp+8]`; right-to-left describes the ABI push model, not a required temporal order for stores into a preallocated outgoing area; alignment padding is at the high-address end; ABI-S07 and ABI-L14 assert the final layout |

## Source-of-truth rules

1. `01_LANGUAGE_SPEC.md` defines source-language syntax and observable semantics.
2. `02_OWNERSHIP_AND_BORROW_CHECKER.md` defines MIR ownership/loan analysis and destruction elaboration; it may not relax source-language semantics.
3. `03_IR_AND_OPTIMIZATION_SPEC.md` defines the target-independent verified SSA contract; every lowering must preserve source semantics.
4. `04_X86_64_BACKEND_SPEC.md` defines the custom x86-64 backend and the private ABI lowering.
5. `05_ABI_CONFORMANCE_FIXTURES.md` plus `10_ABI_FIXTURE_MANIFEST.json` define executable ABI evidence requirements; the manifest is data, not a replacement for prose semantics.
6. `06_TOOLCHAIN_CLI_AND_DIAGNOSTICS.md` owns diagnostic code assignments and command/flag validity. Other documents must reuse those codes.
7. `08_EXECUTION_PLAN_AND_QUALITY_GATES.md` sequences implementation; it cannot defer correctness requirements from the normative documents.
8. If a contradiction is discovered during implementation, compilation must stop at the affected feature; the change must update the normative spec, changelog, fixtures and manifest before implementation resumes.

## Remaining implementation-time work (not specification gaps)

- Choose and record the final language/project name and exact compiler toolchain versions.
- Pin the LLVM bootstrap/reference release and GNU assembler/linker/C++ compiler versions.
- Pin and review the maintained x86-64 psABI revision and relevant Intel/AMD ISA manual revisions at implementation release time.
- Implement the specified fixtures and prove them on x86-64-v1 hardware or a feature-masked emulator.
- Validate all claimed performance results on reproducible workloads and publish raw samples.

These are release-environment and implementation tasks. They do not authorize the implementation to invent source semantics or omit conformance gates.


## v2.1 errata applied after package audit

| Area | Defect | Correction |
|---|---|---|
| Stack arguments | Callee-visible address order was reversed in the backend prose, ABI fixture prose and manifest assertions | First memory-assigned argument is at `[rsp+8]`; following memory arguments occupy successively higher addresses in source/lowered order; the psABI conceptual push order is right-to-left, while reserved outgoing-area stores may be emitted in any order |
| Raw-pointer casts | Source cast legality and IR pointer conversion signatures did not specify the same conversion matrix | Defined safe reference-to-raw and `*mut T` to `*const T` conversions; unsafe raw-pointer reinterpretation; `usize`-only pointer/integer casts; no raw-pointer-to-reference or function/data-pointer casts |
| Module root | Language required `--module-root`, but CLI omitted its option contract | Added `--module-root=PATH`, valid for package compilation commands, optional only when no external module is imported; no implicit search fallback |
| Module diagnostics | Missing external module file and missing declaration shared an imprecise error description | Unresolved module file/cycle is `E0204`; missing item in a loaded module is `E0201` |
| Standard-library exports | `AllocError` and `IoError` appeared in the core API block; `Allocator` appeared public in the language module map but internal in runtime spec | Moved public error enum declarations to `alloc` and `io`; marked `Allocator` internal/non-importable in both documents |
| Scope summary | Re-audit summary repeated item number 11 | Renumbered subsequent entries consecutively |

# M7 implementation — generic templates, traits and closures

Base: M6 documentation commit `b8f431a` (code `2511b8d07d5e`).
User authorization: M7 only, after M6 PASS (`m03209`). Owner approved the
typed-model engine boundary on 2026-11-15 (`SCOPE.md` §12).

## Scope boundary (honest limitation)

The source frontend inherited from the approved bridge is scalar (`i32`, `bool`, `()`):
it has no nominal types, trait/generic syntax or closure syntax. M7 is therefore
implemented and evidenced at the same typed-model boundary used by the M5/M6
ownership passes: a compiler-owned typed generic/trait model and closure
environment model, exercised by synthetic, minimized fixtures.

This adds no parser/type-checker bypass and no accepted source construct. The
engine is ready to be connected when the full frontend exposes those constructs.
It is **not** a claim that source-level generics/traits/closures are parsed yet.

## Generic/trait engine

`include/langc/sema/generics.h`, `src/sema/generics.cpp`:

- Types: primitives, nominal types with arguments, generic parameters,
  references, arrays.
- Declarations: nominal types (fields, variants, type parameters, package
  locality, user drop), traits (method signatures), trait impls, inherent impls,
  generic functions (type parameters, bounds, calls, cost).
- Checking: duplicate declarations; unknown type/arity; generic parameter
  validity; trait method receiver/duplicate rules; impl method completeness,
  signatures and extra methods; local/foreign orphan rule; reserved `Copy` impls and a
  validated local `Drop` impl; overlapping impl detection by unification.
- Lookup: inherent methods before trait methods; exactly one applicable trait
  method; associated (receiver-less) inherent functions.
- Bounds and monomorphization: arity and trait bounds (`E0304`), substitution of
  parameter/result types, recursive instance discovery, cycle detection, depth,
  instance-count and code-size budgets (`E0703`).
- Derivation: structural `Copy`, user-`Drop` override and `needsDrop`.

Bounds are per type parameter (`parameter_bounds`) for functions, traits, impls
and methods. Method lookup checks receiver kind, argument types and an optional
trait-in-scope list. Monomorphization budgets are package-cumulative, with
defaults of 10,000 instances, depth 64 and code size 8,192. A valid local
`Drop` impl is accepted; `Copy` remains reserved. `Vec`/`String` are modeled
non-Copy and needing drop.

## Closure engine

`include/langc/analysis/closure.h`, `src/analysis/closure.cpp`:

- Explicit captures with mode, `Copy`/drop metadata, mutability, shared/mutable
  reference metadata and referent region.
- Rejections: implicit capture, `&mut` capture, shared capture whose referent
  does not outlive the closure environment (`E0408`).
- Capability inference: reads keep `Fn`; mutation upgrades to `FnMut` and needs a
  mutable capture plus mutable closure binding; moving a non-`Copy` capture
  upgrades to `FnOnce`.
- Call rules: `FnMut` requires mutable binding; `FnOnce` may be called once;
  repeated use after move and repeated `FnOnce` call are `E0402`.
- Cleanup: one state per capture, reverse capture order, moved/uninitialized/
  no-drop captures skipped, one drop event per residual capture, idempotent
  environment cleanup. FnOnce residual cleanup happens in the callee call, once;
  the caller's later cleanup is a no-op. Use after drop or consumption is E0402.
  Duplicate captures are E0408. Capture Copy/drop flags are derived from the
  generic type checker when supplied. Closure types implement Fn/FnMut/FnOnce
  bounds with the normative capability subset relation.

## Gate traceability

| Required gate item | Evidence |
|---|---|
| Positive/negative generic fixtures | `testPositiveGenericMonomorphization`, `testWrongTypeArgumentCount`, `testBoundsAndImplementations` |
| Trait/coherence fixtures | `testOverlappingAndDisjointImplementations`, `testOrphanRule`, `testTraitMethodCompletenessAndSignature`, `testReservedCopyAndDropImpls`, `testDuplicateDeclarations` |
| Static method lookup | `testInherentPriorityAndAmbiguity` (inherent priority, ambiguity, associated function) |
| Monomorphization limits | `testMonomorphizationCycleAndBudgets` (cycle, depth, instances, code size) |
| Closure capture/lifetime | `testImplicitCaptureRejected`, `testMutableReferenceCaptureRejected`, `testSharedReferenceLifetime`, `testMutateImmutableCaptureRejected` |
| Fn/FnMut/FnOnce | `testNonCapturingIsFn`, `testFnMutationUpgradesToFnMut`, `testFnMutRequiresMutableBinding`, `testFnOnceCalledOnlyOnce`, `testUseAfterMove`, `testCopyMoveDoesNotConsumeOrDowngrade` |
| FnOnce multiple capture move + reverse residual cleanup | `testFnOnceMultipleMovesAndReverseCleanup`, `testFnOnceMovesTwoCapturesAndDropsResidualInReverse`, `testMovedCaptureNotDroppedTwice`, `testCallerDoesNotDropAfterFnOnceConsumption` |
| Copy/drop behavior | `testCopyAndDropDerivation`, `testDropImplBoundAndVecCopies`, `testDropRequiresNeedsDrop`, `testDropReverseOrder` |
| Use after drop/consumption, duplicate captures | `testUseAfterDropRejected`, `testConsumedEnvironmentUseRejected`, `testDuplicateCaptureRejected` |
| Derived capture metadata and capability bounds | `testDerivedCopyAndDropFlags`, `testClosureTypeSatisfiesCapabilityBound`, `testClosureCapabilityBounds` |
| Per-parameter bounds, method lookup, defaults/cumulative budgets | `testPerParameterBounds`, `testMethodArgumentsReceiverAndScope`, `testGenericImplSubstitutionSelfAndTraitArguments`, `testLookupBoundsAndDropCoherence`, `testDefaultAndCumulativeBudgets` |
| Same-name trait/impl params, alpha/isolated method generics, shadowed generics, duplicate method generics, provable nested bounds | `testMethodGenericsAssociatedAndTraitBounds` |
| Generic trait arguments, impl bounds in lookup and inherent signature substitution | `testGenericImplSubstitutionSelfAndTraitArguments`, `testLookupBoundsAndDropCoherence` |
| Drop validation/coherence, malformed impl self types and closure instance keys | `testLookupBoundsAndDropCoherence`, `testClosureInstanceKeysAndMalformedImpl`, `testMalformedTypeIsDiagnosedNotCrash` |
| Call after environment drop | `testCallAfterDropRejected` |
| Generic impl substitution, `Self`, trait arguments and generic `Drop` | `testGenericImplSubstitutionSelfAndTraitArguments`, `testDropImplBoundAndVecCopies` |
| Malformed type guards, exact 64/65 depth and 8192/8193 code limits | `testMalformedTypeIsDiagnosedNotCrash`, `testDefaultAndCumulativeBudgets` |
| Capturing closure Copy/drop and deduplicated duplicate captures | `testCapturingClosureIsNotCopy`, `testDuplicateCaptureRejected` |

Test counts: 21 generic tests, 24 closure tests, 18 ctest targets.

Source-frontend integration for generic/trait/closure syntax is explicitly
deferred under the owner-approved amendment; see `reports/m7/TRACEABILITY.md`.

## Verification

`reports/m7/run_checks.sh` runs GCC/Clang debug/release/ASan/UBSan plus
ASan+UBSan, all 18 ctest targets per configuration, format/tidy, bridge/M3/M4
contracts, both new unit binaries in all sanitizer configurations, ELF and
instrumentation checks. Results are recorded in `checks.tsv`, `test_counts.tsv`
and `logs/`.

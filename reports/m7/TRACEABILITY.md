# M7 traceability — approved typed-model engine boundary

Owner approval: 2026-11-15, option 1, recorded in `SCOPE.md` §12 and
`PROJECT_LEDGER.md` ("M7 Owner Decision"). This is an explicit, owner-approved
scope amendment consistent with the accepted M5/M6 typed-model evidence model.

## Delivered at the approved boundary

| Normative requirement | Engine evidence | Fixture evidence |
|---|---|---|
| Generic templates/parameters, per-parameter bounds (`01_LANGUAGE_SPEC.md` §5.4) | `Type`, `GenericFunction::parameter_bounds`, bound validation, substitution | `testPositiveGenericMonomorphization`, `testBoundsAndImplementations`, `testPerParameterBounds` |
| Coherence/orphan, non-overlap (`§5.4`) | `GenericChecker::check` orphan/overlap checks | `testOverlappingAndDisjointImplementations`, `testOrphanRule` |
| Trait/inherent/associated lookup (`§5.4`) | `resolveMethod`, `resolveAssociated` with receiver kind, arguments and trait scope | `testInherentPriorityAndAmbiguity`, `testMethodArgumentsReceiverAndScope` |
| Trait method completeness/signature (`§5.4`) | `sameSignature`, completeness/extra-method checks | `testTraitMethodCompletenessAndSignature` |
| Copy/Drop rules (`§5.4`, `02` §10) | structural `isCopy`/`needsDrop`, validated local `Drop` impl, `Drop` bound | `testDropImplBoundAndVecCopies`, `testCopyAndDropDerivation` |
| Monomorphization cycle/depth/instance/code-size limits (`§13`, E0703) | package-cumulative solver, defaults 10,000/64/8,192 | `testMonomorphizationCycleAndBudgets`, `testDefaultAndCumulativeBudgets` |
| Explicit captures; implicit/&mut/outlived rejection (`§13`, E0408) | `ClosureChecker` capture checks | `testImplicitCaptureRejected`, `testMutableReferenceCaptureRejected`, `testSharedReferenceLifetime`, `testDuplicateCaptureRejected` |
| Fn/FnMut/FnOnce inference and call rules (`§13`) | capability state, `ClosureChecker::type`, `GenericChecker::implementsTrait` Fn-family bounds | `testNonCapturingIsFn`, `testFnMutationUpgradesToFnMut`, `testFnMutRequiresMutableBinding`, `testFnOnceCalledOnlyOnce`, `testClosureCapabilityBounds`, `testClosureTypeSatisfiesCapabilityBound` |
| Per-capture state, move-once, use-after-drop/move (`§13`, E0402) | per-capture `CaptureState` | `testUseAfterMove`, `testUseAfterDropRejected`, `testConsumedEnvironmentUseRejected`, `testCopyMoveDoesNotConsumeOrDowngrade` |
| FnOnce residual cleanup reverse order exactly once (`§13`) | callee-side `dropResidual`, caller no-op after consumption | `testFnOnceMultipleMovesAndReverseCleanup`, `testFnOnceMovesTwoCapturesAndDropsResidualInReverse`, `testMovedCaptureNotDroppedTwice`, `testCallerDoesNotDropAfterFnOnceConsumption` |
| Caller metadata derived from types (`§13`) | `ClosureChecker(..., GenericChecker*)` derives Copy/drop | `testDerivedCopyAndDropFlags`, `testDropRequiresNeedsDrop` |

## Explicitly deferred (not complete at source level)

- Parsing and type-checking of generic parameters on functions/types, trait/impl
  declarations, `where`/bounds syntax, and closure expressions is **not implemented**.
  The frontend still accepts only the approved scalar bridge subset.
- Source-level method-call syntax, trait-in-scope name resolution, closure capture
  inference from source expressions, and physical representation/lowering of generic
  instances and closure environments are deferred.
- The deferred work remains normative for v2.1 and must be assigned to a future
  source-frontend milestone; it is not dropped or waived. This file is the
  owner-visible status record for that gap.
- M7 is not claimed complete at the v2.1 source-language level. No M8 work is
  authorized by this amendment.

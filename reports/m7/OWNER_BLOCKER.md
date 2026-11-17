# M7 OWNER_BLOCKER

**RESOLVED 2026-11-15:** owner approved option 1, the typed-model engine boundary.
Recorded in `SCOPE.md` §12, `PROJECT_LEDGER.md` and `reports/m7/TRACEABILITY.md`.
The historical decision text below is retained as evidence.

Date: 2026-11-15
Milestone: M7 (generics, traits, closures)
Base: `b8f431a` (M6 docs; M6 code `2511b8d07d5e`)
Review: `reports/m7/REVIEW_ROUND_1.md`, verdict `NEEDS_CHANGES`, 2 critical / 9 major / 2 minor.

## Decision required

The independent reviewer's F1 is a scope decision, not an ordinary defect:

> M7 is unreachable from the language compiler; the gate's source-level fixtures are only C++ model tests.
> Correction: wire `GenericChecker`/`ClosureChecker` through typed HIR/sema/driver and add source-level fixtures; **if engine-only is intended, that is an explicit owner scope amendment, not a documented limitation.**

The inherited frontend (approved MVP + bridge) is scalar: it parses `i32`, `bool`, `()` only.
It has no nominal types, arrays-as-values, traits, generics or closure syntax. M7 was
implemented at the same typed-model boundary used by the accepted M5/M6 passes, with
the limitation documented. The reviewer rejects that as sufficient for M7 without an
owner decision.

## Exact owner input needed (choose one)

1. **Approve an M7 scope amendment**: M7 is accepted at the typed-model engine boundary
   (generic/trait/coherence/monomorphization and closure/FnOnce state models with
   synthetic fixtures), matching the M5/M6 precedent. The implementer then fixes the
   remaining 12 in-scope model findings (F2–F13) and reruns review.
2. **Authorize full frontend expansion**: parse and check source-level nominal types,
   generics/bounds, traits/impls and closures, then wire the engine through HIR/sema/driver.
   This is a major addition beyond the approved bridge/frontend boundary and needs
   normative scope approval, not just a defect fix.

## State

- M7 work is staged but not committed; no later milestone started.
- Prior accepted commits preserved: M6 `2511b8d07d5e`, M5 `5b51fd72436e`, bridge `9d33b23f0620`.
- Gate evidence: `reports/m7/checks.tsv` 0 failures, 9 configurations × 18/18.
- Reviewed hash: `81b748e5ffc99b14f0dfe16a8b60002b06042d9ec6ff01c8746cad1f721e0799`.
- Other actionable findings remain: callee-side FnOnce cleanup, 64/10,000 package budgets,
  validated user Drop, Drop bound semantics, Vec/String non-Copy, method signatures,
  per-parameter bounds, use-after-drop, closure capability bounds, orphan `&Local`,
  evidence/log corrections, duplicate captures.

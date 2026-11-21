# M8 round-20 fixes

Round 19 review: `reports/m8/REVIEW_CODE_ROUND_19.md` (0 CRITICAL / 1 MAJOR / 1 MINOR).

| Finding | Fix | Evidence |
|---|---|---|
| M8-R19-1 — provenance/origin passes dereferenced a null `Instruction::type` (SEGV) before the typed pass reached "SSA instruction type is missing" | The typed verifier now rejects a missing instruction type at the top of `verify()` (src/ssa/typed.cpp) before origin/Cfg analysis, and `verifyProvenance` repeats the same guard so the provenance entry point is safe on its own | `null_type_stack_addr`, `null_type_element_addr` fixtures throw `SSA instruction type is missing`; mutation removing the early scan SEGVs (-11) |
| M8-R19-2 — a known + unknown (parameter) select merge was rejected as ambiguous instead of accepted unchecked, contradicting the documented caller-obligation rule | `assign` now handles the ambiguity flag first, then the Unknown-kind adoption (copying kind/id/offset/object from the known arm and setting `unknown`), then kind/id/offset/object contradictions; mixed merges stay unchecked and order-independent | `mixed_select_known_offset` (accept, claim 1); removing the Unknown-kind branch changes the verdict (-6) |

## Behaviour now

- Unknown/foreign origins (function parameters, `ptr.reinterpret.unsafe`, unrecorded producers) remain caller obligations: `element.addr` skips extent verification.
- Two known origins that disagree on object, offset or object size are ambiguous and rejected in either arm order.
- A known Stack/Global origin always needs a concrete extent equal to the base object minus the accumulated constant offset, and a missing instruction type is rejected before any type dereference.

Extent model otherwise unchanged (`reports/m8/OWNER_DECISION_EXTENTS.md`, `BLOCKER_DESIGN.md` §8).

# M8 round-21 fixes

Round 20 review: `reports/m8/REVIEW_CODE_ROUND_20.md` (0 CRITICAL / 1 MAJOR / 1 MINOR).

| Finding | Fix | Evidence |
|---|---|---|
| M8-R20-1 — `inherit` dereferenced a null `Function::values[]` entry (SIGSEGV) even when the defining instruction had a valid type | `inherit` now requires `function.values[from] != nullptr` with the existing diagnostic `SSA value has no type` before reading the kind | `null_value_type` fixture (Select arm defined by a valid Nullconst but with a null value type) throws `SSA value has no type`; mutation deleting the require SEGVs (-11) |
| M8-R20-2 — the provenance missing-type guard was unpinned (no direct `verifyProvenance` fixture) | `provenance_missing_instruction_type` calls `verifyProvenance(fn, analyzeCfg(fn))` directly on a null-`inst.type` StackAddr and asserts the diagnostic | mutation disabling the guard aborts the suite (-6) |

## State

Both verifier entry points now reject malformed type information before any type dereference: `verify()` scans instruction types up front, `inherit` checks value types, and `verifyProvenance()` repeats the instruction-type scan. Unknown/foreign origins remain caller obligations and are never promoted to verified extents (`reports/m8/OWNER_DECISION_EXTENTS.md`, `BLOCKER_DESIGN.md` §8).

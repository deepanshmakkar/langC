# M8 round-22 fixes

Round 21 review: `reports/m8/REVIEW_CODE_ROUND_21.md` (0 CRITICAL / 1 MAJOR / 0 MINOR).

| Finding | Fix | Evidence |
|---|---|---|
| M8-R21-1 — `verify(Program)` dereferenced undefined value ids: indirect noreturn `terminator.callee` and `Instruction::sret` were never validated as value uses in `verify(Function)` | `verify(Function)` now validates the indirect noreturn callee and both `sret` and `environment` through `require_operand` (range, definition, dominance, use-before-definition) plus a non-null value-type check. The program pass additionally guards every `values[...]` dereference for these fields. | `undefined_sret`, `undefined_noreturn_callee` fixtures throw `SSA use of undefined value` with no signal; mutations skipping the sret/environment value-use loop and the indirect-noreturn callee checks abort the suite (-6) |

## State

Every value use that is not in `Instruction::operands` — indirect noreturn callee, `sret`, `environment` — is now a checked SSA use: range, definition, dominance and canonical type. `verify(Function)`, `verifyProvenance` and `verify(Program)` reject malformed type information before any dereference.

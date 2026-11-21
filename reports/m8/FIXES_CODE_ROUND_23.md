# M8 round-23 fixes

Round 22 review: `reports/m8/REVIEW_CODE_ROUND_22.md` (0 CRITICAL / 1 MAJOR / 1 MINOR).

| Finding | Fix | Evidence |
|---|---|---|
| M8-R22-1 — hidden `sret`/`environment` uses were validated with `order = max`, so same-block use-before-definition was not enforced | The opcode validation loop is now indexed and passes the real instruction order (`block.phis.size() + index + 1`) to `require_operand` for `sret` and `environment`; phi/terminator uses keep `max` | `sret_use_before_definition`, `environment_use_before_definition` throw `SSA use before definition in block`; `sret_used_after_definition` passes; mutation replacing `order` with `max` reddens the suite (-6) |
| M8-R22-2 — expected types unchecked in `verify(Function)` | `verify(Function)` now requires `sret` to be a pointer to the call result type and the indirect-noreturn callee to be `pointer -> function -> never` | `sret_not_a_pointer`, `noreturn_callee_type` fixtures; mutations deleting either type check redden the suite (-6) |

## State

Every hidden value use (indirect-noreturn callee, `sret`, `environment`) is range-, definition-, dominance-, order- and type-checked inside `verify(Function)`; the program pass keeps equivalent guards. Suite and 9-configuration gate remain green.

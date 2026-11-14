# Bridge traceability

Status: proposal under owner review. No normative file edited.
Verified against repository revision `c8139176bfb88499c3d2e8742c15da72473bcb4c`.
Normative file blobs at that revision:

- `SCOPE.md`: `88b9bde9102df35e7f675ddab2571d45e8aef76b`
- `00_SCOPE_AUDIT_AND_ARCHITECTURE.md`: `5786895b002a239c6419cd1d1aa5eb01cc73e270`
- `01_LANGUAGE_SPEC.md`: `c67365c3c0040aa96d231a8c833dcb06736016bc`
- `08_EXECUTION_PLAN_AND_QUALITY_GATES.md`: `3ebb6b8e42ae9323ee1cf332dbbb11d25c7dd5f5`

| Requirement | Normative clause | Classification / milestone | Required tests | Lowering / representation dependency |
|---|---|---|---|---|
| Module identity/loading/resolution, `module`, `use`, aliases, qualified paths, visibility, cycles | SCOPE §9.1 bullet 1; Language Spec §§1.4, 14.1–14.3, 485–495; 08 M3 | Pre-M5 bridge | positive/negative module/import/visibility/cycle/JSON-span fixtures | source manager + loader |
| Reserved bundled module paths (`core`, `alloc`, `io`, `fmt`, `math`) | Language Spec §15, 496–500, 506; §14.2, 485–488 | Pre-M5 bridge (reservation/rejection only; item aliases do not rename module paths) | redefinition/shadow rejection; distinct item alias allowed; local/param shadow of imported item; pre-M12 import unsupported | module loader reservation table + alias rules |
| Bundled standard-library declarations/APIs | Language Spec §15, 498–508; 00 Tier B; SCOPE §9.2 M12 | M12/Tier B — not bridge | core/alloc/io/fmt/math item fixtures, runtime/ABI tests | M12 runtime/core library and platform shim |
| `i32 as i32` only | Language Spec §10.1; §427 | Pre-M5 bridge | identity cast, evaluator/LLVM equality, non-cast diagnostics | existing typed HIR/MIR/SSA/LLVM |
| `bool`/`unit` casts | none in Language Spec §§10–11 | Not a language cast; reject | invalid-cast diagnostic | none |
| Integer casts other than `i32→i32` | Language Spec §10.1 | M7 type-system expansion | signed/unsigned widening/narrowing/equal-width matrix | i8/i16/i64/u8/u16/u32/u64/isize/usize representation |
| Float↔integer, float↔float | Language Spec §§10.2, 11 | M7 | truncation/trap/NaN/inf/rounding matrix | f32/f64 representation + IEEE lowering |
| Integer↔`char` | Language Spec §10.3 | M7 | range/surrogate trap, `char as u32` | char representation |
| Function-item→function-pointer | Language Spec §10.4 | M7 | signature/unsafe matching, generic inference, ambiguity | function type + monomorphization |
| Reference/raw-pointer casts | Language Spec §10.5; §427; §441 | M6 | safe `&T→*const T`, `&mut→*mut`, unsafe reinterpret, usize round-trip, fat-pointer rejection | reference/raw-pointer carriers, aliasing/lifetimes |
| Aggregate casts | no cast clause in §§10–11 | Not a language feature | none | none |
| Restricted CTFE over implemented subset | SCOPE §9.1 bullet 3; Language Spec §5.5; 08 M3 | Pre-M5 bridge | const expressions/cycles/step+depth limits/traps/evaluator agreement | typed HIR + bounded evaluator |
| CTFE floats/chars/aggregates | Language Spec §5.5 | M7 after type expansion | const float/char/aggregate constructors, match, limits | f32/f64/char/aggregate layouts |
| Structural `Copy` classification | Language Spec §5.4 line 286 | **M5 prerequisite** | Copy/no-Copy fixtures for primitives/aggregates; user Copy rejected | M5 ownership/places |
| Restricted non-generic built-in `Drop` path | Language Spec §5.4 line 287; drop-order lines 341–343 | **M5 prerequisite** | local non-generic nominal only; exact `fn drop(&mut self)`; no user `Copy`; uniqueness; generated invocation; reverse-field drop glue; restricted move-out validation | M5 drop elaboration/glue + M5 HIR/MIR move analysis |
| Drop-body move-out vs borrow checking | Language Spec §5.4 line 287; §7 rules lines 335–345; SCOPE §9.2 M6 | M5 restricted check; **M6 full borrow/NLL check** | move self/field rejection, field assignment allowed, recursive destructor rejection; M6 reference/alias revalidation | M5 move analysis; M6 borrow checker |
| Generic nominal `Drop` | Language Spec §5.4 line 287 (“after monomorphization”); SCOPE §9.2 M7 | M7 (deferred, not forbidden) | generic nominal destructor fixtures, monomorphized drop glue, uniqueness | M7 generics/monomorphization |
| Compiler-recognized `Drop`/uniqueness, drop glue | Language Spec §5.4 line 287 | **M5 prerequisite** (same restricted path; not general traits) | one-destructor-per-type, reserved Drop, user Drop declaration rules, drop glue order | M5 ownership/drop insertion |
| `needs_drop(T)` predicate | Language Spec §5.5 line 293; §6.2 line 319; drop-order lines 341–343 | **M5 prerequisite** | needs_drop true/false, constants rejection, pattern temporaries, drop order | M5 init/drop flags |
| General/user trait declarations, bounds, resolution, coherence, monomorphization | SCOPE §9.2 M7; §9.3 Tier B; Language Spec §§5.4, 198–205, 284–287; 00 §3 Tier B | M7 — full obligation | trait/impl/method, coherence/orphan, ambiguity, monomorphization limits | generics, bounds, static dispatch |
| User/generic trait declarations, bounds, resolution, coherence, monomorphization | SCOPE §9.2 M7; §9.3 Tier B; Language Spec §§5.4, 198–205, 284–287; 00 §3 Tier B | M7 — full obligation preserved | trait/impl/method, coherence/orphan, ambiguity, monomorphization limits, evaluator/lowering | generics, bounds, static dispatch, monomorphization |
| Generics, closures, NLL, full SSA, optimizers, backend | SCOPE §9.2 M6–M14; §9.3 Tier B | Deferred per original milestones | per original gates | per original milestones |

## Exact conflict recorded

`SCOPE.md` §9.1 bullet 4 + §9.3 Tier A require trait resolution before M5; §9.2 M7 + §9.3 Tier B assign static traits/bounds/coherence/monomorphization to M7; Language Spec §5.4 has no non-generic Tier-A subset. Structural `Copy`, the restricted non-generic `Drop` path and `needs_drop` are separate M5 prerequisites (§§5.4, 5.5, 6.2); M5 performs only restricted move-out validation, while M6 owns the full borrow/NLL checker. Generic nominal `Drop` is M7, not forbidden. §§10.2–10.5 casts require float/char/function-pointer/reference representations. §15 standard-library modules are M12/Tier B, separate from bridge module resolution; §15’s distinct item-alias exception is preserved. No aggregate cast clause exists.

Existing bridge state: modules/imports/visibility/cycles, `i32 as i32`, root CTFE; debug 15/15, bridge 17/17, matrix 0 failures. M4 `5a71cfc85d58` preserved; no bridge commit; M5 not started.

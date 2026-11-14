# Proposed SCOPE.md §§9.1–9.3 amendment (owner approval required)

Status: proposal only. `SCOPE.md` and normative specs are unmodified.
Baseline revision: `c8139176bfb88499c3d2e8742c15da72473bcb4c`.

## Proposed §9.1 replacement

> ### 9.1 Post-MVP bridge — finish enumerated pre-M5 M3 obligations
>
> Before the full v2.1 M5 ownership milestone, complete and independently gate **only**
> these enumerated pre-M5 bridge obligations:
>
> - Module identity and loading; source-file resolution; `module` declarations; item
>   imports, aliases and qualified paths; visibility checks; module-cycle handling.
>   This is module resolution only. The bundled module paths `core`, `alloc`, `io`,
>   `fmt` and `math` are reserved now: they cannot be redefined or shadowed by package
>   modules. Preserve the §15 distinct-alias exception: an `as Alias` clause renames
>   only the imported final item in the current module; it does not rename a module
>   path, and a local/parameter may still shadow an imported item (§14.2). Their
>   declarations and APIs are implemented at M12/Tier B (Language Spec §15);
>   importing a bundled item before M12 is a clear unsupported diagnostic, not an API
>   stub.
> - Explicit casts for the currently implemented type subset. In this subset the only
>   legal cast pair is `i32 as i32` under Language Spec §10.1; `bool` and `unit` have
>   no cast in §§10–11. Every other conversion is deferred to the milestone that
>   supplies its representation and lowering, as listed in
>   `reports/bridge/TRACEABILITY.md`.
> - Restricted compile-time evaluation over the currently implemented type subset,
>   including the specified resource limits, cycle and trap diagnostics.
> - Remaining name/type/inference obligations for that subset. Trait declarations,
>   trait bounds, trait/impl resolution, coherence and monomorphization are **not**
>   bridge obligations; they remain required Tier A work scheduled at M7.
> - Positive, negative, diagnostic, evaluator and lowering fixtures for these
>   obligations; no accepted construct may bypass typed HIR, MIR, ownership analysis,
>   verified SSA and a backend path.
>
> **Gate:** the enumerated module/import/visibility, `i32 as i32`, restricted-CTFE,
> diagnostic and evaluator/lowering fixtures pass, with independent review of the
> specification-to-code/test traceability. Passing this gate completes only the
> enumerated bridge obligations. It is **not** complete normative M3 coverage and
> does **not** claim Tier A completion.
>
> **Sequencing:** bridge PASS authorizes M5 and M6 to proceed. The remaining Tier A
> trait-resolution obligation is scheduled at M7 and is not cancelled, waived or
> reclassified as Tier B-only.

## Proposed §9.2 additions

M5 row addition:

> Three distinct compiler-intrinsic facts are explicit M5 prerequisites, not bridge
> work and not deferred generic/user-trait machinery:
> 1. **Structural `Copy`** — the recursive, no-user-impl classification of primitives,
>    `unit`, raw/function pointers, shared references, arrays/tuples and nominals
>    (Language Spec §5.4, line 286).
> 2. **Compiler-recognized `Drop`/uniqueness** — the built-in reserved `Drop` trait,
>    at most one applicable destructor per concrete type, generated drop glue, and
>    the prohibition on user `Copy`/`Drop` declarations (Language Spec §5.4, line 287).
> 3. **`needs_drop(T)`** — the derived predicate used by initialization, drop flags,
>    constants and pattern temporaries (Language Spec §5.5 line 293; §6.2 line 319;
>    drop order rules lines 341–343).
>
> These are consumed by M5 ownership/drop insertion. M5 also owns a **restricted,
> non-generic built-in `Drop` path**:
> - accept only `impl Drop for LocalNominalType { fn drop(&mut self) { ... } }`
>   where `LocalNominalType` is a non-generic nominal struct/enum local to the package;
> - reject generic/blanket `Drop` **as unsupported pending M7**, not permanently
>   forbidden; reject `Drop` on built-ins/references/pointers/arrays/tuples, user
>   `Copy`, and any additional/incorrect method form;
> - validate uniqueness: at most one applicable destructor per concrete type, with
>   `Copy` and `Drop` mutually exclusive;
> - invoke the destructor only through generated drop glue, never ordinary method
>   lookup; run the user destructor before recursively dropping fields in reverse
>   declaration order, on normal scope exit, assignment replacement and by-value
>   parameter exit.
> - validate Drop-body move-out rules with M5's restricted HIR/MIR move analysis:
>   reject moving `self`, moving any field out of `self`, or recursively invoking the
>   destructor; assignment to a field remains legal. This is not a full borrow
>   checker. M6 owns the full borrow/alias/NLL validation over references and must
>   revalidate these bodies; M5 must not claim M6 borrow-check completion.
>
> Generic nominal `Drop` is deferred to M7, where the same §5.4 rules apply after
> monomorphization. This is a compiler-recognized built-in path, not general trait
> support. General trait declarations, bounds, trait resolution, coherence and
> monomorphization remain M7.

M7 row replacement:

> | **M7 — Generics, traits and closures** | Implement generic templates/bounds,
> trait declarations and resolution, coherence, static method lookup, monomorphization
> limits, explicit closure captures and `Fn`/`FnMut`/`FnOnce` semantics with
> per-capture state and cleanup. Complete the remaining Tier A trait-resolution
> obligations here. |

## Proposed §9.3 Tier A sentence

> - **Tier A remains required** for the flagship: complete frontend and semantics for
>   the documented language subset, CTFE, ownership-aware MIR and borrow/drop
>   analysis, typed SSA/verifier, reference evaluator and LLVM path, core
>   optimizations, initial custom x86-64 backend and required testing. Trait
>   resolution is required for Tier A but is sequenced in M7; it is not cancelled and
>   is not reclassified as Tier B-only.

## Exact legal bridge cast pairs

| Source | Destination | Clause | Status |
|---|---|---|---|
| `i32` | `i32` | Language Spec §10.1 (integer-to-integer cast) | Bridge |
| `bool` | anything | none in §§10–11 | No cast; rejected |
| `unit` | anything | none in §§10–11 | No cast; rejected |
| any other pair | any | §§10.1–10.5 | Deferred per TRACEABILITY.md |

## Clause-level rationale

- `SCOPE.md` §9.1 bullet 4 + §9.3 Tier A require trait resolution, while §9.2 M7 + §9.3 Tier B assign static traits/bounds/coherence/monomorphization to M7. Language Spec §5.4 has no non-generic Tier-A trait subset. The amendment keeps the Tier A obligation but schedules it at M7.
- Language Spec §10.1 defines integer-to-integer casts only. `bool` and `unit` casts are not defined. Therefore the bridge claims only `i32 as i32`. Module resolution is separate from §15 standard-library module implementation (M12/Tier B).
- Language Spec §10.2 (float) needs f32/f64 representation; §10.3 (char) needs char representation; §10.4 needs function types and monomorphization; §10.5 needs reference/raw-pointer carriers and unsafe rules. These are assigned to their representation milestones, not the bridge.
- No aggregate cast is defined by §§10–11. No aggregate-cast feature is asserted.
- Structural `Copy`, the restricted non-generic built-in `Drop` path (uniqueness validation, generated invocation, drop glue and restricted move-out validation), and `needs_drop(T)` are specified in Language Spec §5.4 (lines 286–287), §5.5 (line 293), §6.2 (line 319) and drop-order rules (lines 341–343); they are consumed by M5 ownership/drop insertion. M6 owns the full borrow checker/alias/NLL validation (SCOPE §9.2 M6; Language Spec §7 rules, lines 335–345); M5's restricted move-out check is not a substitute. Generic nominal `Drop` remains at M7 (§5.4 line 287: rules apply after monomorphization).

## Preserved clauses

Unchanged: SCOPE §§9.2 M5/M6/M8–M16, §9.3 Tier B/C; Language Spec §§5.4, 6.1, 10.1–10.5, 11; 08 M3/M5/M7 gates; 00 Tier A/B definitions.

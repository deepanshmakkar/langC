MILESTONE: M8 (round 17)
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 3  MINOR: 3
FINDINGS: R17-1, R17-2, R17-3 (MAJOR); R17-4, R17-5, R17-6 (MINOR)

## Integrity / evidence verified
- `sha256sum -c reports/m8/M8.diff.sha256` → `reports/m8/M8.diff: OK`.
- Recomputed `git diff HEAD -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/M8.diff.sha256' | sha256sum` → `3253e9c01089301b129ccf57b71ca54c6e6d6623547eecf593283078fe55ff25` (matches request). HEAD `36e4df34f662`.
- `reports/m8/checks.tsv` 78 rows, no FAIL; `test_counts.tsv` 9 configs × 19/19; logs present (`run_checks.sh` covers ctest all presets, clang-format `--dry-run --Werror`, clang-tidy, CLI/contract/golden/e2e/instrumentation).
- Ran myself: repo fixture binary `build/debug/langc_ssa_ir_tests` → rc 0. Built independent probe against the repo's `build/debug/lib*.a` (no repo writes; scratch in `/home/debianuser/w`).

## Findings

**R17-1 — MAJOR — unknown provenance is silently promoted by a second merge**
`src/ssa/typed.cpp:965-968`. `assign` sets `unknown = true` only when one side's `kind == OriginKind::Unknown`. The intermediate value of `select(valid, base, param)` is stored as `{Stack, id, unknown=true}`; merging it again with the plain `{Stack, id, unknown=false}` base falls through to the same-kind branch (`:961`) and leaves `unknown=false`, so the extent is enforced.
Evidence (probe): `v1=select(valid,s4,param); v2=select(valid,s4,v1)` → `THROW: SSA element address extent length mismatch`; operand-swapped `v2=select(valid,v1,s4)` → `ACCEPT`. Identical behaviour through a carrier base (`select(valid,data,select(valid,data,param))` → `THROW: SSA element address length mismatch`; swapped → `ACCEPT`), and through a `Phi` (same throw). Verdict depends only on operand order.
Spec: `reports/m8/OWNER_DECISION_EXTENTS.md` ("unknown/foreign provenance is never promoted to a verified extent"; origins propagate through projections/select/phis); spec `03_IR_AND_OPTIMIZATION_SPEC.md:56,63,120`.
Required fix: in the `:965` branch also set `unknown = true` when `existing->second.unknown || origin.unknown` (message from round 16 F1 was only partially fixed).
Acceptance check: new fixtures `unknown_second_merge` / `unknown_second_merge_carrier` / `unknown_second_merge_phi` (claimed length 2, stack extent 1) must `verify(fn)` without throwing.

**R17-2 — MAJOR — ambiguity detection is order-dependent when an unknown contributor merges first**
`src/ssa/typed.cpp:957-968`. Once an entry's kind is `Unknown`, a later merge with a known origin only sets `unknown = true` and never records the known `{kind,id}`, so a *second* known origin is compared against `Unknown` and the `existing->second.kind != OriginKind::Unknown` condition is false → no `ambiguous`.
Evidence (probe, same contributor set `{s4,s5,param}`): `v1=select(valid,param,s4); v2=select(valid,v1,s5)` → `ACCEPT`; `v1=select(valid,s4,s5); v2=select(valid,v1,param)` → `THROW: SSA element address origin is ambiguous`; `v1=select(valid,s4,param); v2=select(valid,v1,s5)` → `THROW ... ambiguous`. Same set, different verdicts.
Spec: `OWNER_DECISION_EXTENTS.md` ("disagreeing origins rejected"); `03_IR_AND_OPTIMIZATION_SPEC.md:211,214` (distinct stack objects do not alias; foreign pointers may alias — a merge of two known stack origins must not silently lose both identities).
Required fix: when `existing.kind == Unknown` and `origin.kind != Unknown`, adopt `origin`'s `kind`/`id` (keeping `unknown = true`) so a later differing known origin trips `:957`.
Acceptance check: fixture `unknown_then_two_stack_origins` must throw `SSA element address origin is ambiguous`; combined patch (R17-1+R17-2) keeps all 78 fixtures green (verified: `suite_rc=0`).

**R17-3 — MAJOR — `verify` dereferences an unchecked result pointee (SEGV)**
`src/ssa/typed.cpp:1106-1107` (`*inst.type->pointee`, `layoutOf(*inst.type->pointee)`) runs before the element.addr shape rule `src/ssa/typed.cpp:1536-1544` that validates `kind == Pointer && pointee`. `verifyProvenance` is public (`include/langc/ssa/provenance.h:22`).
Evidence: `element.addr` with result type `i32` (or a null `TypePtr`) → plain `Segmentation fault`, rc 139; ASan: `SEGV on unknown address 0x000000000000`, `#0 langc::typed_ssa::layoutOf ... src/ssa/provenance.cpp:836:18`, `#1 langc::typed_ssa::verify ... src/ssa/typed.cpp:1107:48`. Expected diagnostic: `SSA element address malformed` (`:1537`).
Spec: verifier must reject malformed IR, never trap/have UB (`03_IR_AND_OPTIMIZATION_SPEC.md:122,141` "otherwise the verifier rejects it"; `SCOPE.md:511-524`).
Required fix: guard the extent block with `inst.type->kind == Type::Kind::Pointer && inst.type->pointee` (or move the shape rule ahead of `:1090`); check `operand_type` availability similarly before `layoutOf`.
Acceptance check: fixture `element_addr_bad_type` expects `SSA element address malformed`; running it under `-fsanitize=address` exits 0 with the throw.

**R17-4 — MINOR — the unknown mechanism is a redundant double guard and only half-covered by fixtures**
`src/ssa/typed.cpp:1109-1110` early-out and `:1136` `!origin.unknown` gate are each individually removable with the suite still green (`suite_rc=0`), because either alone suppresses the check. Removing only `:1109-1110` flips probe `unknown_carrier_mismatch` from `ACCEPT` to `THROW: SSA element address carrier mismatch`, i.e. the early-out is load-bearing for carrier/global-kind unknown origins but no fixture covers that path (only the stack-kind path via `select_stack_param_extent`).
Required fix: keep exactly one suppression point and add fixtures for unknown-over-carrier and unknown-over-global (claimed length mismatch of 1, must `verify`).
Acceptance check: disabling the remaining `unknown` test turns at least three fixtures red.

**R17-5 — MINOR — global extent ignores statically known projection offsets**
`src/ssa/typed.cpp:1133-1134` uses `symbol->size` only; `field.addr`/`ptr.offset.unsafe` inherit the same `Global` origin with no offset metadata.
Evidence (probes): `global_field_offset` (`GlobalSymbol` size 8 over `struct{i32,i32}`, `field.addr(...,1)`, element `i32`, claimed 2) → `ACCEPT` though only 1 element remains from byte offset 4; `global_ptr_offset` (size 4, `ptr.offset.unsafe(base,1)`, claimed 1) → `ACCEPT` though the base is one element past the object.
Spec: `03_IR_AND_OPTIMIZATION_SPEC.md:120` (exact index/matching `BoundsProofId`); `OWNER_DECISION_EXTENTS.md` (extent bounded by the named object; proof length constant == extent in elements). Recording the offset in `Origin` is the minimal sound extension; accepting must not depend on it silently.
Acceptance check: `global_field_offset` and `global_ptr_offset` fixtures throw `SSA element address extent length mismatch` (or the origin stores the offset and the extent shrinks accordingly).

**R17-6 — MINOR — misleading diagnostic for element larger than the object**
`src/ssa/typed.cpp:1131-1132`: `symbol->size % element.size != 0` emits `SSA global size is not a multiple of the element size` also when `size < element.size` (e.g. size 2, `i32`), where the real fault is that the object cannot hold one element. Split the require (`size == 0 || size >= element.size`, then divisibility) so fixtures pin distinguishable messages.

## Round 13–16 regression status
- R16-F1 (mixed known+unknown promoted): **still present**, narrower — see R17-1.
- R16-F2 (global extent unpinned): fixed and load-bearing — disabling `:1133-1134` → `suite_rc=134`, `no throw: global_extent_oversized (expected extent length mismatch)`.
- R16-F3 (zero-size/non-divisible silent): fixed and load-bearing — disabling the two `element.size > 0` requires → `no throw: zero_size_element`; disabling the divisibility require → `no throw: global_size_not_multiple`; both `suite_rc=134`.
- R16-F4 (same-kind ambiguity unpinned): fixed — disabling `require(!entry->second.ambiguous, ...)` (`:1103`) → `no throw: element_addr_ambiguous_origin`, `suite_rc=134`.
- R16-F5 (stack extent identically 1): fixed by the type rule at `src/ssa/typed.cpp:1536-1544` (element type equals base pointee), not by the extent code; the stack branch's `extent_elements` is structurally always 1.
- Round-17 positives hold: `select_stack_param_extent` ACCEPT, `global_extent_positive` ACCEPT, `global_size0_claim0` ACCEPT, `global_umax`/`global_size0_claim1` throw, `unknown_bad_proof_index` still throws `SSA bounds proof index mismatch` (proof/index/token/dominance checks are not bypassed by unknown).

## Evidence I ran
`sha256sum -c` + recompute; fixture binary; 4 independent probe binaries (17 cases) linked against `build/debug/lib*.a`; probe re-linked under 6 source mutants compiled from `src/ssa/typed.cpp` (control identical-copy `suite_rc=0`; M1 disable unknown branch 0; M1c 0 but carrier-unknown probe flips; M1d 134; M2 134; M3 134; M4 134; M5 134; M6 minimal fix 0 with two probe flips); combined R17-1+R17-2 patch → ambiguity cases all throw, two-hop cases all accept, full suite rc 0.

Skipped: no run of `run_checks.sh` (presets/ASan-matrix/clang-format/tidy not re-executed; only the fixture binary plus my ASan probe). Risk: R17-1/R17-2 are order-dependent, so a fixture set that only permutes one operand order can pass while real lowering still promotes unknown provenance.
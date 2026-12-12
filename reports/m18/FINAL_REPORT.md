# M18 — Structs and enums

Owner authorization: `m00885` ("continue on the next milestone") continuing D17
(`SCOPE.md` §12, `reports/post-m16/ROADMAP.md`). Scope decision recorded as D19 in
`research/DECISION_LOG.md` and `SCOPE.md` §15.

## Delivered subset

| Capability | Status |
| --- | --- |
| `struct Name { field: type, ... }` declarations (module top level, `pub` accepted) | implemented |
| `enum Name { Variant, Variant(type), ... }` declarations | implemented |
| Aggregate names usable as local type annotations | implemented |
| Struct literals `Name { field: expression, ... }` | implemented |
| Enum construction `Enum::Variant` and `Enum::Variant(payload)` | implemented |
| Scalar field read `place.field` (incl. nested paths) | implemented |
| Field assignment `place.field = expression;` (requires `let mut`) | implemented |
| Whole-value aggregate assignment `place = place;` (copies every leaf) | implemented |
| Aggregate value copy on binding and assignment | implemented |
| `match` over enums, `bool` and integer scrutinees | implemented |
| Patterns `_`, `true`/`false`, integer literals, `Enum::Variant[(binding)]` | implemented |
| Exhaustiveness (`E0501`) and duplicate/unreachable arms (`E0502`) | implemented |
| Both backends (`native`, `llvm`) agree on the M18 corpus | implemented |

Deferred and reported as `E0701`: aggregate parameters and results, enum payloads of
aggregate type, pointers/references to aggregates, generic/recursive aggregates,
cross-module aggregates, `impl`/`Drop`, `match` on a struct, direct field access on an
enum, `if let`/`while let`, OR/guard/nested patterns, and the M17 exclusions that remain
(`!` on `bool`, `loop`, `var`).

## Implementation notes

Aggregates are flattened during semantic analysis into one scalar local per leaf
(`__tag`/`__payload.<Variant>` for enums, dotted paths such as `inner.z` for nested
structs). HIR, MIR, SSA, the typed projection, both backends and the ownership analysis
therefore stay scalar; no aggregate ABI, register class or IR value kind was introduced.
The flattening is the reason aggregate parameters, aggregate results and aggregate enum
payloads are deferred rather than half-supported. Every payload slot of an enum value is
written when the value is constructed (unselected slots get a zero) so that an arm
reachable only through another variant cannot trip a read-before-initialization error;
the tag makes those values unobservable.

Files changed (14 modified, 1 deleted, 33 added fixtures/goldens):

- `include/langc/frontend/ast.h`: `Type::Kind::Named`, `AggregateDecl` (with
  `module_path`), `FieldDecl`, `FieldInit`, `Pattern`, `MatchArm`,
  `Expr::Kind::{StructLiteral, Field, Match}`, `Stmt::place`,
  `Program::aggregates`/`aggregate_ids`/`root_module`.
- `include/langc/frontend/parser.h`, `src/frontend/parser.cpp`: `parseAggregate`,
  `parseMatch`, `parsePattern`, named types, struct-literal and field-access postfix,
  field assignment targets, `match` as a block-like expression.
- `src/frontend/ast.cpp`: teardown arms for the new expression kinds and `Stmt::place`.
- `src/frontend/package.cpp`: aggregates survive module flattening with their module path,
  the root module path is recorded, `Enum::Variant` paths are no longer rejected as
  unresolvable module items, and the resolver walkers traverse the new expression kinds.
  Only the current module's own aggregates suppress the unresolved-path error
  (`isAggregateName`), so a cross-module enum path is `E0701`, not `E0201`.
- `include/langc/sema/hir.h`, `src/sema/analyzer.cpp`: aggregate registry (root module
  only), flattening, construction/field/match/assignment analysis, the new diagnostics and
  rejection of aggregate parameters/results.
- `CMakeLists.txt`: `langc_m18_parity`.
- Test changes listed under "Coverage".

## Coverage

New cross-backend corpus `tests/parity/m18/` (8 programs, each with an `.expected` exit
code; both backends must match, must run without diagnostics and must exit as expected):

| Fixture | Exit | What distinguishes a wrong implementation |
| --- | --- | --- |
| `struct_basic.lang` | 7 | literal field values are actually stored |
| `struct_nested.lang` | 11 | nested struct literal and dotted read |
| `struct_field_assign.lang` | 43 | `let mut` field write |
| `struct_copy.lang` | 5 | copy on binding does not alias: the source is mutated (`a.x = 99; a.y = 99;`) after the copy and the expected exit is still 5 |
| `enum_unit.lang` | 2 | both unit variants matched separately (Red→1, Green→2) |
| `enum_payload.lang` | 42 | both `Zero` and `Value(41)` matched (5, 42) |
| `match_integer.lang` | 30 | literal 0, literal 1 and the `_` arm all distinguished |
| `match_bool.lang` | 1 | `true` and `false` arms distinguished (1, 2) |

`./tests/parity/cross_backend.sh build/debug/langc tests/parity/m18` →
`Cross-backend parity checks: 8, failures: 0`.

New negative goldens in `tests/golden/negative/`, registered in `tests/m2/golden_test.sh`:

| Fixture | Code |
| --- | --- |
| `unknown_field.lang` | `E0201` |
| `duplicate_variant.lang` | `E0202` |
| `duplicate_field_init.lang` | `E0202` |
| `nonexhaustive_match.lang` | `E0501` |
| `duplicate_pattern.lang` | `E0502` |
| `duplicate_integer_pattern.lang` | `E0502` |
| `bad_payload.lang` | `E0201` |
| `pattern_scrutinee_mismatch.lang` | `E0504` |
| `field_type_mismatch.lang` | `E0301` |
| `struct_literal_mismatch.lang` | `E0301` |
| `field_on_scalar.lang` | `E0301` |
| `aggregate_param.lang` | `E0701` |
| `immutable_field.lang` | `E0409` |
| `trait_decl.lang` | `E0701` |

`struct_decl.lang` was removed because a top-level `struct` is now legal; the M2 contract
script checks a `trait` declaration instead of a `struct` declaration for the same
`E0701` "unsupported top-level item" contract. The contract script also gained a
cross-module check: a `pub struct` in `mods::defs` referenced from `crate` must fail with
`E0701`.

## Gates (post-round-2-fix tree, `final3`)

| Configuration | Command | Result | Log |
| --- | --- | --- | --- |
| Clang Debug | `cmake --build build/debug && ctest --test-dir build/debug --output-on-failure` | 37/37 passed, 587.31 s | `reports/m18/final3-{build,ctest}-debug.log` |
| Clang Release | `cmake --build build/release && ctest …` | 37/37 passed, 220.45 s | `reports/m18/final3-{build,ctest}-release.log` |
| Clang ASan | `cmake --build build/asan`; `ctest -E '^langc_check_contract$'` | 36/36 passed, 64.04 s | `reports/m18/final3-ctest-asan-rest.log` |
| Clang ASan (contract) | `./tests/m2/frontend_contract_test.sh build/asan/langc` | passed rc=0, 17m26s | `reports/m18/final3-check-contract-asan.log` |
| Clang UBSan | `cmake --build build/ubsan`; `ctest -E '^langc_check_contract$'` | 36/36 passed, 58.04 s | `reports/m18/final3-ctest-ubsan-rest.log` |
| Clang UBSan (contract) | `./tests/m2/frontend_contract_test.sh build/ubsan/langc` | passed rc=0 | `reports/m18/final3-check-contract-ubsan.log` |
| Clang ASan+UBSan | `cmake --build build/asan-ubsan`; `ctest -E '^langc_check_contract$'` | 36/36 passed, 69.59 s | `reports/m18/final3-ctest-asan-ubsan-rest.log` |
| Clang ASan+UBSan (contract) | `./tests/m2/frontend_contract_test.sh build/asan-ubsan/langc` | passed rc=0, 49m37s | `reports/m18/final3-check-contract-asan-ubsan.log` |
| GCC 14.2 Debug | `cmake --build build/gcc`; `ctest -E '^langc_check_contract$'` | 36/36 passed, 45.19 s | `reports/m18/final3-ctest-gcc-rest.log` |
| GCC 14.2 Debug (contract) | `./tests/m2/frontend_contract_test.sh build/gcc/langc` | passed rc=0, 10m09s | `reports/m18/final3-check-contract-gcc.log` |

Configuration flags: ASan `-fsanitize=address -fno-omit-frame-pointer`; UBSan
`-fsanitize=undefined -fno-sanitize-recover=all -fno-omit-frame-pointer`; ASan+UBSan
`-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer`; GCC via
`-DCMAKE_CXX_COMPILER=g++`.

Environment adaptations (recorded, not waived):

1. `langc_check_contract` exceeds CTest's 1500 s default in every sanitizer
   configuration, so the CTest suites are run with `-E '^langc_check_contract$'` and that
   script is run directly. Every run finished rc=0 with "M2 contract checks passed".
2. GCC Release cannot build at HEAD for a pre-existing reason unrelated to M18:
   `tests/unit/native_call_test.cpp:80` (`add.results = {next};`) trips
   `-Werror=array-bounds` inside `std::vector::operator=(initializer_list)`. GCC Debug is
   used, as in M15/M17.
3. `langc fmt --check` reports the new fixtures as unformatted. Formatting is not an M18
   gate; the formatter joins `}` with the following statement and reflows `match` arms
   (pre-existing behaviour, reproducible with a `while` body). Its output re-parses and
   the fixtures test semantics, not layout.

## Diagnostics exercised

`E0201` unknown type/field/variant, missing field, payload arity; `E0202` duplicate
aggregate, field, variant, local, pattern binding, duplicate struct-literal field; `E0301`
field/initializer/pattern type mismatch, struct literal naming another type, field access
on a scalar; `E0409` field assignment through an immutable binding; `E0501`
non-exhaustive match; `E0502` duplicate/unreachable arm (including `0` versus `0i32`);
`E0504` pattern incompatible with the scrutinee; `E0701` every deferred construct.

## Review round 1 — NEEDS_CHANGES, all findings fixed

Full result: `reports/m18/review-round1.txt` (`del_mxbvgyht_0a8v`, fresh context,
`opencode-go/hy4-flash`). Verdict 0 critical / 6 major / 4 minor. Frozen diff reviewed:
`sha256 0d396946dd666e6558a41a2fb22cd10e518432f5b712c09ee61eb885f031f71c`.

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| F1 | MAJOR | Aggregates declared in a dependency module became visible unqualified in the root module (`src/frontend/package.cpp:838-842`) | `AggregateDecl::module_path` is recorded at load time, `Program::root_module` carries the root module, the analyzer indexes only root-module aggregates and reports `E0701` "`Point` is declared in module `mods::defs`; cross-module aggregates are unsupported in this milestone" otherwise | `.tmp/r2/xmod` probe; `tests/m2/frontend_contract_test.sh` cross-module check |
| F2 | MAJOR | A struct literal naming a different struct was accepted (`src/sema/analyzer.cpp:1243`) | `emitAggregateValue` resolves `aggregate_name` and emits `E0301` "expected `Point`, found `Other`" | `tests/golden/negative/struct_literal_mismatch.lang` |
| F3 | MAJOR | Duplicate initializer for one field silently kept the last value (`src/sema/analyzer.cpp:1255-1260`) | second initializer for a field emits `E0202` "duplicate field `x` in `Point` initializer" | `tests/golden/negative/duplicate_field_init.lang` |
| F4 | MAJOR | A block-bodied match arm with a non-`unit` value was accepted (`src/sema/analyzer.cpp:1707-1723`) | `armBody` checks the analysed block type and emits `E0701` for anything but `unit`/`never`/error | `tests/golden/negative/nonunit_arm.lang` |
| F5 | MAJOR | Integer-pattern duplicates were compared as token text, so `0` and `0i32` both matched and a `return`-arm variant reached MIR ("multiple terminators") (`src/sema/analyzer.cpp:1820`) | duplicates are keyed on the parsed numeric value; the probe now reports `E0502` and exits 1 | `tests/golden/negative/duplicate_integer_pattern.lang` |
| F6 | MAJOR | Whole-value aggregate assignment (`b = a;`) was rejected with `E0701` (`src/sema/analyzer.cpp:1502,2098`) | `analyzeAssign` routes an aggregate target through `emitAggregateValue`, which copies every leaf after the mutability check | `.tmp/r2/f6.lang` (struct, exit 3), `.tmp/r2/nested_assign.lang` (nested field assign, exit 32) |
| F7 | MINOR | Pattern/scrutinee incompatibility used `E0201`/`E0301` instead of `E0504` (`src/sema/analyzer.cpp:1786,1811,1834`) | bool-pattern-on-non-bool, integer-pattern-on-non-integer and variant-pattern-on-non-enum emit `E0504` | `tests/golden/negative/pattern_scrutinee_mismatch.lang` |
| F8 | MINOR | Field access on a scalar used the visibility code `E0203` (`src/sema/analyzer.cpp:1345`) | emits `E0301` | `tests/golden/negative/field_on_scalar.lang` |
| F9 | MINOR | Positive fixtures constructed only one value, so a lowering that always selected the last arm would still pass | `match_bool`/`match_integer`/`enum_unit`/`enum_payload` now exercise both bool arms, literals `0`/`1`/`_`, both unit variants and both payload states | `tests/parity/m18/` (8 fixtures) |
| F10 | MINOR | The report referenced `reports/m18/review-round1.txt` before it existed | the review result is saved at that path; every referenced evidence file now exists | `reports/m18/` |

Fixing F9 exposed a second-order defect that the review did not name: matching a value
constructed as one variant while a different variant's arm reads its payload produced a
false `E0401` (the payload leaf was never initialized). `emitVariantValue` now writes every
payload slot of the enum on construction, so the false positive is gone; the values are
unobservable because the tag selects exactly one variant.

Re-running the six configurations after the fixes produced the gate table above (Debug
37/37, Release 37/37, ASan/UBSan/ASan+UBSan/GCC 36/36 plus a direct contract run each).

## Known limitations

- Aggregate parameters and results, aggregate enum payloads, aggregate pointers and
  cross-module aggregates are `E0701` (documented in `SCOPE.md` §15).
- `match` arms are statements; the match expression is always `unit`, so a match whose
  arms all `return` cannot satisfy a non-unit function result.
- `if let`/`while let`, OR-patterns, guards and nested patterns are `E0701`.
- Pattern binding of a payload copies the payload scalar; no move semantics are added.
- `src/sema/analyzer.cpp` `analyzeForPart` keeps only the first lowered statement of a
  `for` init/step clause, so an aggregate `let` in a `for` header would be truncated. No
  fixture uses it; recorded as a known limit.
- Enum payload slots are eagerly zeroed on construction (see above); the extra stores are
  observable only in code generation, not in program behaviour.

## Review round 2 — NEEDS_CHANGES, all findings fixed

Full result: `reports/m18/review-round2.txt` (fresh context, `opencode-go/hy4-flash`).
Verdict 0 critical / 3 major / 2 minor. Frozen diff reviewed:
`reports/m18/m18.diff`.

| ID | Severity | Finding | Fix | Evidence |
| --- | --- | --- | --- | --- |
| M1 | MAJOR | A struct literal naming an unknown (`Ghost{}`) or foreign-module (`Other{}`) type was accepted when the annotation named a valid root struct (`src/sema/analyzer.cpp:1305-1311`) | `lookupAggregateName` requires the literal name to resolve to a root-module aggregate: unknown names emit `E0201` "unknown type", names declared in another module emit `E0701` "cross-module aggregates are unsupported in this milestone"; a root aggregate different from the target still emits `E0301` | `.tmp/review-m18c/f1bypass.lang` (`E0201`, rc 1), `.tmp/review-m18c/xmod/main.lang` (`E0701`, rc 1) |
| M2 | MAJOR | An enum assignment committed the tag before evaluating the payload, so `e = E::B({ e = E::A; 7 });` left `A` selected (exit 1, spec order violated) | `emitAggregateValue` builds struct literals and enum constructions in a staging local (`stagingOf`/`commitStaging`): every initializer/payload is evaluated into staging leaves first, target leaves are written only afterwards | `.tmp/review-m18c/sideeffect_assign.lang` (exit 7) |
| M3 | MAJOR | Struct leaves were written per-initializer, so `p = Point { x: { p.x = 9; 1 }, y: p.x };` read the already-written `x` (exit 11 instead of 10) | same staging commit: all field initializers are evaluated before the first target leaf is written | `.tmp/review-m18c/sideeffect_struct.lang` (exit 10) |
| M4 | MINOR | `src/frontend/package.cpp` suppressed the unresolved-path error for aggregates from any module, so a cross-module `Foreign::V` reported `E0201` unknown enum instead of `E0701` | `isAggregateName(module, name)` only matches declarations in the current module; other modules' paths fall through to the `E0701` unresolved-path error | `.tmp/review-m18c/xmod/main2.lang` (`E0701`, rc 1); in-module `Enum::Variant` still resolves in sema |
| M5 | MINOR | `struct_copy.lang` never mutated the source after copying, so an aliasing copy would still pass | fixture now assigns `a.x = 99; a.y = 99;` after `let b: Point = a;`; expected exit stays 5 | `tests/parity/m18/struct_copy.lang` |

Existing goldens and parity fixtures were re-checked after the staging change: the fixes
only reorder evaluation/commit inside aggregate construction and tighten name resolution,
and the six-configuration gates were re-run on the post-fix tree (gate table above,
`final3` logs).

## Review round 3 — PASS

Full result: `reports/m18/review-round3.txt` (`del_mxkjcf6t_peye`, fresh context,
`opencode-go/hy4-flash`, medium). Verdict: `PASS`, 0 critical / 0 major / 0 minor,
`FINDINGS: NONE`, on the frozen diff `reports/m18/m18-round3.diff`
(sha256 `092b3bb8d18fb76afcd49d1715989536308b7ed95594ffc49075f7b9b94f8db9`).
The reviewer independently re-probed M1–M5 on `build/debug/langc` (both backends where
run-based), verified round-1 fixes were not regressed in the hunks it inspected, and
confirmed the `final3` CTest tails (37/37 Debug/Release, 36/36 rest suites). At review
time `final3-check-contract-asan-ubsan.log` was still empty (rerun pending); it has
since completed rc=0 (49m37s, log updated) with no code change — the working-tree diff
sha256 still equals the reviewed frozen diff. Two earlier reviewer attempts
(`del_mxki5suj_4g22` watchdog timeout on long suites, `del_mxkips7o_vxk1` empty reply)
produced no verdict and are not counted as review rounds.

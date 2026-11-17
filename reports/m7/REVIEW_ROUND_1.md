I'll start by reading the key project documents and verifying the diff.MILESTONE: M7
VERDICT: NEEDS_CHANGES
CRITICAL: 2  MAJOR: 9  MINOR: 2

FINDINGS:

F1 CRITICAL — M7 is unreachable from the language compiler; the gate’s source-level fixtures are only C++ model tests.
file:line: `src/driver/main.cpp:180-182` (driver invokes only borrowing); `CMakeLists.txt:246-258` (model tests); `reports/m7/M7_IMPLEMENTATION.md:6-16`.
spec: `SCOPE.md:411`; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62`; `01_LANGUAGE_SPEC.md:278,463`.
evidence: clean rebuild shows `nm -C build/debug/langc | grep -c 'langc::sema::GenericChecker'` = 0 and same for `ClosureChecker`; `grep` finds no call sites outside definitions/tests; no source can parse generics/traits/closures; all 18 tests construct `Program` structs in C++.
correction: wire `GenericChecker`/`ClosureChecker` through typed HIR/sema/driver and add source-level positive/negative fixtures; if engine-only is intended, that is an explicit owner scope amendment, not a documented limitation.
acceptance: `langc check` accepts/rejects generic/trait/closure source fixtures with expected E0304/E0408/E0703; production symbols appear in `langc`; `nm` count >0; at least one end-to-end positive and negative program.

F2 CRITICAL — `FnOnce` residual cleanup is caller-side, not callee-side; the test enshrines the wrong ownership model.
file:line: `src/analysis/closure.cpp:133-148` (`call` sets `consumed` but never drops residual captures); `src/analysis/closure.cpp:150-163` (`dropEnvironment` is the only cleanup and works after consumption); `tests/unit/closure_test.cpp:200-206`.
spec: `02_OWNERSHIP_AND_BORROW_CHECKER.md` §4.3 and §8; `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:61-62`.
evidence: probe output `consumed=1 calls=1 drops_before=0`, `caller_drop_after_consume=1 a`; test calls `dropEnvironment()` after `call()` and asserts drop 1, despite its name “CallerDoesNotDrop…”; `M7_IMPLEMENTATION.md:57` falsely claims “leaves residual cleanup to the callee exactly once.”
correction: move residual drop to normal callee return (reverse order, exactly once); caller clears the outer flag before transfer and must not call `dropEnvironment` afterward; add a callee cleanup API/state.
acceptance: test where `call()` performs the residual drops; caller drop after `call()` is rejected/no-op; exact drop count/order asserted; ASan/UBSan no double-drop/leak; test name and behavior agree.

F3 MAJOR — Default monomorphization budgets violate the normative 64/10,000 limits and are per-call, not per-package; no instance-budget test.
file:line: `include/langc/sema/generics.h:133-136` (`max_instances=256`, `max_depth=32`); `src/sema/generics.cpp:496-542` (limits checked against a fresh local `result`; `instances.size() >= max_instances`); `tests/unit/generics_test.cpp:237-268` (only cycle, depth override, code-size).
spec: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:153` (depth 64, 10,000 instances per package); `:58-62`; `01_LANGUAGE_SPEC.md` §13.
evidence: independent probe: 40-deep legal chain → `instances=33 diags=1 [E0703 recursion depth limit]`; 300 distinct instances → `instances=256 diags=1 [E0703 instance budget]`. `M7_IMPLEMENTATION.md:67` claims the test covers “instances,” but the test has no `max_instances` reference.
correction: set defaults to 64/10,000; accumulate instances/code size per package across roots; add default-limit and package-accumulation tests.
acceptance: 40-deep chain succeeds by default; 300 instances succeed; 10,001st instance and 65th depth edge produce E0703; two roots totaling >10,000 fail; overrides still tested.

F4 MAJOR — The checker rejects the language’s only legal destructor form and treats `user_drop` as an unvalidated bypass.
file:line: `src/sema/generics.cpp:334-338` rejects any `TraitImpl` named `Drop` with E0304; no validation of `NominalType::user_drop` (`include/langc/sema/generics.h:47`) for local-only, receiver shape, or body restrictions.
spec: `01_LANGUAGE_SPEC.md` §5.4 (user destructor declared only as `impl Drop for LocalNominalType { fn drop(&mut self) … }`; Drop only local nominal; method exactly `&mut self`, no params/generics, implicit unit; no move out/recurse).
evidence: probe with local `Local`, builtin `Drop`, and `TraitImpl Drop for Local` with `drop(&mut self)` → `drop_impl_diags=2 [E0304 reserved trait ‘Drop’] [E0304 extra implementation method ‘drop’]`; foreign nominal with `user_drop=true` → `foreign_user_drop_diags=0`.
correction: accept and validate the local nominal `impl Drop` form (including exact signature and body restrictions); reject foreign/builtin Drop; remove or strictly map the `user_drop` flag.
acceptance: positive local `impl Drop` accepted; foreign/builtin `impl Drop` rejected; malformed receiver/params/generics rejected; `user_drop` cannot bypass local-only or shape validation.

F5 MAJOR — `implementsTrait("Drop")` returns `needsDrop`, so `T: Drop` is satisfied without any Drop implementation.
file:line: `src/sema/generics.cpp:413-419`.
spec: `01_LANGUAGE_SPEC.md` §5.4 (Drop trait is implemented by a destructor; `needs_drop` is a separate property); §13.
evidence: probe: `Outer { Inner }`, `Inner.user_drop=true`, `Outer` has no Drop impl → `outer_needsDrop=1 outer_implementsTrait_Drop=1`.
correction: make `implementsTrait("Drop")` require a validated actual Drop impl (or validated `user_drop` destructor), never structural `needsDrop`; keep `needsDrop` separate.
acceptance: a type with only droppy fields returns `needsDrop=true`, `implementsTrait("Drop")=false`; a type with a valid destructor returns both expected values; generic bound `T: Drop` rejects the former.

F6 MAJOR — `Vec`/`String` are not forced non-Copy/non-drop in the type model; `Vec<i32>` is structurally Copy.
file:line: `src/sema/generics.cpp:610-670` (`isCopy` only checks fields/user_drop; `needsDrop` only fields/user_drop); `tests/unit/generics_test.cpp:38-45` (`addVec` declares `Vec<T> { data: T }`, no `user_drop`, ignoring `element_copy`).
spec: `01_LANGUAGE_SPEC.md` §5.4 (“Vec never Copy”; String never Copy; Copy/Drop derivation); §13.
evidence: direct path: `Vec<i32>` has one i32 field and no `user_drop` → `isCopy` returns true; `needsDrop` returns false. No test asserts otherwise.
correction: model built-in Vec/String as non-Copy and needs-drop, or require validated drop declarations for them; add explicit tests.
acceptance: `!isCopy(Vec<i32>)`, `!isCopy(String)`, `needsDrop(Vec<i32>)` true; `Vec<&mut i32>` and `Vec<NeedsDrop>` remain non-Copy; Copy derivation still passes for plain structs.

F7 MAJOR — Method/signature model cannot implement §5.4 resolution: no argument types, no in-scope trait set, and `self` vs `&self` is indistinguishable.
file:line: `src/sema/generics.cpp:426-469` (`resolveMethod(receiver,name,needs_mutable_receiver)` only unifies receiver and name; iterates all trait impls); `src/sema/generics.cpp:135-141` (`sameSignature` compares only `has_receiver`/`mutable_receiver`); `include/langc/sema/generics.h:50-53`.
spec: `01_LANGUAGE_SPEC.md` §5.4 (exactly one in-scope impl satisfying receiver and argument types; signature must match receiver form; ambiguity error).
evidence: API has no argument parameter; tests call `resolveMethod(Type::nominal("Thing"), "show")` only; `sameSignature` cannot distinguish `self` from `&self`.
correction: add argument types and an in-scope trait/impl set to resolution; substitute and match parameter/result types; add receiver-kind enum (value/ref/refmut) and compare in `sameSignature`.
acceptance: overload choice differs by argument types; two applicable impls produce ambiguity; `self` vs `&self` mismatch produces E0304; out-of-scope impl is ignored.

F8 MAJOR — Generic bounds are one shared list for all parameters; trait/impl/method bounds are absent.
file:line: `include/langc/sema/generics.h:87-90` (`GenericFunction::bounds` comment “all parameters share these bounds”); `src/sema/generics.cpp:553-563` (every concrete arg checked against every bound); `reports/m7/M7_IMPLEMENTATION.md:38` admits the limitation.
spec: `01_LANGUAGE_SPEC.md` §5.4 (traits have methods and generic bounds; signature generic parameter/bound structure); §13.
evidence: `fn f<T: A, U: B>` is unrepresentable; bounds are not attached to `TraitDecl`, `TraitImpl`, or `MethodSignature`.
correction: per-parameter bounds; bounds on traits/impls/methods; substitute and check each parameter against its own bounds.
acceptance: `f<T: A, U: B>` accepts T:A/U:B and rejects T:B; trait/impl bound mismatch is E0304; monomorphization checks per-parameter bounds.

F9 MAJOR — `use()` accepts a capture after it has been dropped/uninitialized.
file:line: `src/analysis/closure.cpp:83-130`; only `state.moved` is checked at `:91`; `dropEnvironment` sets `initialized=false` at `:160`, but `use` never checks `initialized`.
spec: `02_OWNERSHIP_AND_BORROW_CHECKER.md` §4.3 (per-capture initialized/moved/drop state); `01_LANGUAGE_SPEC.md` §13; E0402.
evidence: probe: `use_after_drop_new_diags=0` after `dropEnvironment()`; `testDropRequiresNeedsDrop`/`testDropReverseOrder` never call `use` afterward.
correction: reject `use` when `!state.initialized` with E0402 (and when the environment is consumed); add a use-after-drop test.
acceptance: read/mutate/move after `dropEnvironment` produces E0402; no state transition occurs; test covers all three uses.

F10 MAJOR — Closure capture `copy`/`needs_drop` are caller-supplied flags and the callable capability is not connected to generic `Fn`/`FnMut`/`FnOnce` bounds.
file:line: `include/langc/analysis/closure.h:16-24` (`ClosureCapture::copy`, `needs_drop` inputs); `src/analysis/closure.cpp:16-34` (constructor trusts them); `src/sema/generics.cpp:413-419` (only Copy/Drop/named impls; no closure capability).
spec: `01_LANGUAGE_SPEC.md` §13 (capture semantics from types; closure types pass to generic functions under matching callable bounds); `02_OWNERSHIP_AND_BORROW_CHECKER.md` §4.3.
evidence: a caller can mark a non-Copy type `copy=true` and move it without FnOnce/no drop; the checker never consults `GenericChecker`; no `Fn`/`FnMut`/`FnOnce` trait impl model exists.
correction: derive `copy`/`needs_drop` from `Type`/`GenericChecker`; model the closure type with Fn/FnMut/FnOnce impls; connect to `implementsTrait`/bounds.
acceptance: a non-Copy capture cannot be marked Copy; moving it yields FnOnce and residual drop; a generic `F: Fn()` bound accepts a non-capturing closure and rejects FnOnce; tests cover both.

F11 MINOR — Orphan check rejects `impl ForeignTrait for &Local` because only a top-level nominal self type is inspected.
file:line: `src/sema/generics.cpp:342-348`.
spec: `01_LANGUAGE_SPEC.md` §5.4 (“outermost nominal self type” local).
evidence: probe: foreign trait `Foreign`, local nominal `Local`, `impl Foreign for &Local` → `ref_local_orphan_diags=1 [E0304 orphan … for foreign type ‘&Local’]`.
correction: strip reference/pointer wrappers to find the outermost nominal type before the local check; add positive/negative orphan tests.
acceptance: `impl Foreign for &Local` accepted; `impl Foreign for &ForeignNominal` rejected; existing local/foreign cases unchanged.

F12 MAJOR — Gate evidence overstates coverage and contains a pass-if-missing check.
file:line: `reports/m7/M7_IMPLEMENTATION.md:67` claims instance-count coverage; `tests/unit/generics_test.cpp:237-268` has no instance test; `reports/m7/run_checks.sh:2` says “M6 gate checks”; `reports/m7/run_checks.sh:112` passes release-uninstrumented when `build/release/langc` is missing (`! nm … | grep`); test logs are 33–72 bytes with no output.
spec: `08_EXECUTION_PLAN_AND_QUALITY_GATES.md:58-62`; M7 gate evidence requirement.
evidence: independent clean-copy run did get 18/18 in all 9 configs, but the instance-limit claim is unsupported; `! nm` succeeds on a missing binary; logs do not show test output.
correction: add the missing instance/default-limit tests; correct the report claim; rename script to M7; make release checks explicitly require the binary; save full command output/logs.
acceptance: `testMonomorphizationCycleAndBudgets` covers defaults and instance overflow; `run_checks.sh` fails when the release binary is absent; report traceability matches test names; logs contain output.

F13 MINOR — Duplicate capture names are not rejected; state and drops can target the same logical capture twice.
file:line: `src/analysis/closure.cpp:16-34` (no duplicate check); `:37-44` (`indexOf` returns first); `:150-163` (iterates all states).
spec: `02_OWNERSHIP_AND_BORROW_CHECKER.md` §4.3 (one state per capture); `01_LANGUAGE_SPEC.md` §13.
evidence: constructor accepts `{a,a}`; `use("a")` affects only the first; `dropEnvironment` can emit two drops for one name.
correction: reject duplicate capture names in the constructor with E0408; test.
acceptance: duplicate capture list is rejected; no duplicate state/drop event; existing capture tests unchanged.

EVIDENCE:
- Diff identity verified: `git diff --cached --binary -- . ':(exclude)reports/m7/diff.sha256'` = `81b748e5ffc99b14f0dfe16a8b60002b06042d9ec6ff01c8746cad1f721e0799`; 185018 bytes; `cmp` identical to `reports/m7/M7.diff`; `reports/m7/diff.sha256` matches.
- Independent clean-copy rebuild (staged index, `/dev/shm`): gcc debug/release/asan/ubsan and clang debug/release/asan/ubsan/asan-ubsan each 18/18 ctest; both new binaries rc=0 in all 9; 18 tests registered; no repo writes.
- Coherence verified: disjoint `i32`/`bool` and `Vec<T>`/`i32` accepted; `Vec<T>`/`Vec<i32>` overlap rejected; orphan local nominal accepted; `&Local` false rejection F11.
- Monomorphization verified: cycle/depth/code-size paths; instance path works but defaults reject legal 40-deep/300-instance cases (F3).
- Closure verified: reverse residual order works in the model; multiple move works; caller/callee ownership is wrong (F2); use-after-drop accepted (F9); all-moved residual is 0.
- Gate checks: `reports/m7/checks.tsv`, `reports/m7/test_counts.tsv`, `reports/m7/run_checks.sh`, `reports/m7/logs/`; I reran the 9 ctest configurations and both new binaries, not the full 74-check script.
- No files in the repository were modified.
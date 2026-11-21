MILESTONE: M8 (round 19)
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: M8-R19-1 src/ssa/typed.cpp:1018,:1076; M8-R19-2 src/ssa/typed.cpp:964-966,:977-985
EVIDENCE: reports/m8/checks.tsv; reports/m8/test_counts.tsv; reports/m8/M8.diff.sha256; reports/m8/logs/; reports/m8/REVIEW_CODE_ROUND_18.md; reports/m8/FIXES_CODE_ROUND_19.md; reports/m8/OWNER_DECISION_EXTENTS.md; reports/m8/BLOCKER_DESIGN.md §8

## Findings

### M8-R19-1 — MAJOR — provenance pass still SEGVs on a malformed instruction type
- **Files/lines:** src/ssa/typed.cpp:1018 (`inst.type->kind` in StackAddr object-size propagation, added by the R18-4 fix), src/ssa/typed.cpp:1076 (`inst.type->kind` in the ElementAddr guard). The explicit check `require(inst.type != nullptr, "SSA instruction type is missing")` exists only at src/ssa/typed.cpp:1340, i.e. *after* the provenance block.
- **Spec/contract:** 03_IR_AND_OPTIMIZATION_SPEC.md:124-131 (typed instruction/result well-formedness); reports/m8/BLOCKER_DESIGN.md §8 ("Null-pointee pointer values are unrepresentable … the verifier rejects"), and the verifier's own missing-type diagnostic at typed.cpp:1340.
- **Evidence:** hand-built `verify()` probes (function with StackAddr and an ElementAddr whose `Instruction::type` is null, constant index and a matching bounds proof) both terminate with **SIGSEGV (signal 11)**. ASan/UBSan build reports:
  `/home/debianuser/projects/compiler/src/ssa/typed.cpp:1018:36: runtime error: member access within null pointer of type 'element_type' (aka 'langc::typed_ssa::Type')`
  `SUMMARY: UndefinedBehaviorSanitizer: undefined-behavior … typed.cpp:1018:36`
  The ElementAddr case is hit only when the delta is a constant (otherwise `offset_known=false` breaks first) — a minimal no-proof probe instead throws "SSA element address lacks bounds proof", which masked the crash in the round-18 tests.
- **Why it matters:** this is the same defect class as round-18 finding M8-R18-2 (unguarded dereference in the provenance pass) and was introduced/left by the round-19 change; the verifier crashes instead of rejecting malformed IR with its documented diagnostic.
- **Correction:** check `inst.type != nullptr` once per instruction at the top of the verification loop *before* provenance (moving the :1340 check is sufficient), or guard both derefs and ensure :1189 (`require(inst.type->kind == … "SSA element address malformed")`) is also reached only with a checked type.
- **Acceptance:** null-type StackAddr and ElementAddr probes throw `SSA instruction type is missing` (no SIGSEGV); ASan+UBSan clean; unit fixtures for both opcodes.

### M8-R19-2 — MINOR — mixed unknown/known select arms now rejected, not "accepted unchecked"
- **Files/lines:** src/ssa/typed.cpp:964-966 (offset-equality ambiguity clause) is evaluated before the Unknown-kind adoption at src/ssa/typed.cpp:977-985. A parameter origin has kind Unknown and default offset 0, so `select(valid, param, stack.field1)` compares 0 vs 4 and becomes ambiguous.
- **Contract:** reports/m8/OWNER_DECISION_EXTENTS.md point 5 ("Unknown or foreign provenance (parameters, ptr.reinterpret.unsafe) … is accepted unchecked"); BLOCKER_DESIGN.md §8's explicit conservative-false-reject list (aggregate.copy/memcpy, extractvalue on enum, zero-size copy) does not include this case, and round 18 accepted it.
- **Evidence:** probe results: `select(valid, param, stack.field1)` → `THROW: SSA element address origin is ambiguous` in **both** operand orders; `select(valid, param, stack.field1_dynamic_offset)` → `ACCEPT` (unchecked). So the reject is order-independent but new and fixture-free.
- **Correction:** gate the offset/object-size comparison on both origins having non-Unknown kind (adopt Unknown first, set `unknown=true`), restoring unchecked acceptance; or add this to §8 as a documented false reject.
- **Acceptance:** mixed select accepted unchecked, known/known differing offsets still "ambiguous", known+unknown offsets still "offset is not statically known"; fixture added.

## Verified as correct (independent evidence)

- **Frozen diff:** recomputed worktree diff (excluding the report copies) sha256 = `db7088eecc9bf373c328ca2f5266096d1a6f3888cef39ccde479b0d7d115435a`, identical to reports/m8/M8.diff.sha256; base 36e4df34f662.
- **Focus 1 (order independence):** select of stack arms (claim 1) → `SSA element address origin is ambiguous` in both arm orders; global field0/field1 → ambiguous both orders; known+dynamic offset → `SSA element address offset is not statically known` both orders; same for phi merges (known/known and known/unknown) and two distinct stack allocations. R18-1 resolved.
- **Focus 2 (operand guards):** FieldAddr/PtrOffsetUnsafe on a pointer with null pointee and on a non-pointer throw `SSA element address offset is not statically known`, no crash. R18-2's operand part resolved; the `inst.type` part is M8-R19-1.
- **Focus 3 (concrete extent):** StackAddr `ptr<i32>` alloc 4, offset 4 → claim 0 accepted, claim 1/2 → `SSA element address extent length mismatch`, offset 2^63 → `offset is not statically known`. Stack object comes from the StackAddr pointee (`pair{i32,i32}` alloc 4, field 1: claim 1 accepted, claim 2 mismatch). R18-3/R18-4 resolved.
- **Focus 4 (mutations, official suite linked against mutated typed.cpp):**
  - remove offset-ambiguity clause → abort 134, `no throw: select_known_offsets (expected origin is ambiguous)`.
  - disable `offset_known` merge → abort 134, `unexpected diagnostic in select_known_unknown_offset: expected 'offset is not statically known', got 'SSA pointer offset malformed'` (still detected, though only via message mismatch because that fixture uses the pointer parameter as a PtrOffsetUnsafe delta — an integer delta would make the fixture stronger).
  - remove FieldAddr guard → SIGSEGV 139; remove PtrOffsetUnsafe guard → SIGSEGV 139.
  - replace extent require with `continue` → abort 134, `no throw: stack_oob_offset2 (expected not statically bounded)`.
  - use projection result as Stack object → abort 134, uncaught `SSA element address extent length mismatch` (stack_field_claim1).
  All six are load-bearing.
- **Focus 5 (evidence):** reports/m8/checks.tsv = 78 PASS / 0 FAIL; reports/m8/test_counts.tsv = 9 configurations × 19/19. Log mtimes are uniformly 21:05:04 because run_checks.sh:22 rewrites them with `find … -exec sed -i`; build artifacts 20:51–20:56 and sources 20:24/20:44 are consistent with a real run (build/ is wiped per compiler). I also ran `./build/debug/langc_ssa_ir_tests` and `./build/asan-ubsan/langc_ssa_ir_tests` → rc=0 both.
- **Scope/owner boundary:** only CMakeLists.txt, include/langc/ssa/{provenance.h,typed_ir.h}, PROJECT_LEDGER.md, SCOPE.md, src/driver/main.cpp (verify wiring only), src/ssa/{provenance.cpp,typed.cpp}, tests/unit/ssa_ir_test.cpp changed; no spec/frontend/sema/lexer edits, SCOPE.md:511-524 gate respected. Option-3 boundary is documented; no unknown/dynamic origin was promoted to a verified extent in any probe.

Skipped: the repo gate `reports/m8/run_checks.sh` (wipes build/, tens of minutes); relied on its saved logs plus direct binary runs and my own mutation builds. Risk: M8-R19-1 is only reachable via hand-built typed IR, not through `fromSsa` output, unless a future producer emits a null instruction type.
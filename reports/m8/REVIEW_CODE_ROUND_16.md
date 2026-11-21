**MILESTONE: M8 (round 16)**
**VERDICT: NEEDS_CHANGES**
**CRITICAL: 0 MAJOR: 2 MINOR: 3**
**FINDINGS:** F1 src/ssa/typed.cpp:962-970 (+1007-1012, 972-976) · F2 src/ssa/typed.cpp:1110-1114 / tests/unit/ssa_ir_test.cpp:3196-3245 · F3 src/ssa/typed.cpp:1110-1114, 1030-1037 · F4 tests/unit/ssa_ir_test.cpp:2829-2905 · F5 src/ssa/typed.cpp:1089-1101 + reports/m8/FIXES_CODE_ROUND_16.md
**EVIDENCE:** reports/m8/M8.diff.sha256, reports/m8/checks.tsv, reports/m8/test_counts.tsv, reports/m8/run_checks.sh, baseline + 5 mutant builds and 18 probe cases run (below)

## Integrity (verified)

- `sha256sum -c reports/m8/M8.diff.sha256` → `reports/m8/M8.diff: OK` = `c0e73fc72d0afe4d7c76f6165f724aee26527544e6f35de2161a0f667d62bfb7`.
- Recomputed `git diff HEAD -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/M8.diff.sha256' | sha256sum` = `c0e73fc7…bfb7` — **match**. HEAD `36e4df34f662f26f693886523479bdc1a871476c`. Only unstaged worktree delta is `AM reports/m8/M8.diff.sha256` (recorded line moved from `7d97f02a…` to `c0e73fc7…`), consistent with the frozen diff; no untracked files.

## Findings

### F1 — MAJOR — mixed known+unknown provenance is silently promoted to a verified extent
`file:line` src/ssa/typed.cpp:962-970 (`inherit` returns early on `from == kNoValue` and also silently ignores a source that has **no** `pointer_origin` entry), applied to Select at 1007-1012 and phis at 972-976.
`spec` OWNER_DECISION_EXTENTS §4 ("disagreeing origins are rejected"), §5 + BLOCKER_DESIGN §8 ("Unknown/foreign provenance is never promoted to a verified extent"), 03:120, 03:214; contradicts the verifier's own comment at src/ssa/typed.cpp:929-932.
`evidence` (probes against build/debug/liblangc_ssa.a, all functions otherwise legal):
- `select_stack_param_1` (select of `stack.addr` and a function parameter) → **ACCEPT**; `select_stack_param_2` (same, claimed length 2) → **THROW** `SSA element address extent length mismatch`. The throw proves the select inherited the Stack origin and was verified against a 1-element stack object although it may be the parameter.
- `select_carrier_param_1` (select of `fatref.data` and a parameter, carrier proof carrier=0) → **ACCEPT**; with a deliberately mismatched proof length (`carrier_select_known_arm_len1`, carrier length 1, proof length 2) → **THROW** `SSA element address length mismatch` — inheritance of the carrier origin confirmed.
- `global_select_known_arm_extent` (select of `global.addr` size 4 and a parameter, proof length 2) → **THROW** `SSA element address extent length mismatch` — inheritance of the Global origin confirmed.
An unknown-origin value is accepted unchecked, so absent promotion these three throws would be ACCEPTs. This is exactly the promotion the owner forbade.
`required fix` Distinguish "ambiguous among known origins" (reject, current behaviour) from "has at least one unknown contributor" (accept unchecked, no extent). In `inherit` (src/ssa/typed.cpp:962-970), when the source value is pointer/FatRef-typed and has no `pointer_origin` entry, set an `unknown_contributor` flag on the destination instead of doing nothing; gate the extent/carrier block at 1085-1121 on `!unknown_contributor`. Do not turn this into a hard error — the value is a caller obligation, not a contradiction.
`acceptance check` New fixtures `select_stack_param`/`phi_stack_param`/`select_carrier_param`/`phi_carrier_param`: with a proof length *different* from the known arm's object/carrier length they must be **accepted** (unchecked), while the pure-stack/pure-global/original-carrier positives and `element_addr_ambiguous_origin` keep their current results. Mutation: making `inherit` treat an absent source as the destination again must red the suite.

### F2 — MAJOR — the declared-global extent-length rule has no fixture and is not load-bearing
`file:line` src/ssa/typed.cpp:1110-1114; fixtures tests/unit/ssa_ir_test.cpp:3196-3245.
`spec` 03:117/03:120, 03:141 (globals are compiler-known immutable constant data), OWNER_DECISION §1/§4, FIXES_CODE_ROUND_16 "declared globals bounded by object sizes".
`evidence` `global_extent_positive` only covers size 4 / length 1 (a pass for every implementation, including none) and `global_extent_unknown_symbol` covers the symbol lookup only. There is no declared-global/length-mismatch case. Mutation **M5** (delete only `if (element.size > 0 && symbol->size % element.size == 0) extent = …`, keeping the symbol require) → build rc 0, **whole suite rc 0 (green)**, 78/78 PASS unchanged, while a probe with declared size 4 and claimed length 2 flips from THROW `SSA element address extent length mismatch` to **ACCEPT**. The core round-16 claim for globals is unproven by the gate.
`required fix` Add `global_extent_oversized` (declared `GlobalSymbol{symbol, 4}`, i32 element, proof length constant 2) expecting `SSA element address extent length mismatch`.
`acceptance check` M5 must make the suite fail (rc 134, `no throw: global_extent_oversized`); baseline must pass.

### F3 — MINOR — non-divisible object size and zero-size element silently skip the extent check
`file:line` src/ssa/typed.cpp:1110-1114 (`% element.size == 0` else no extent) and 1030-1037 (`!element.size` or non-divisible → `nullopt`).
`spec` OWNER_DECISION §1/§4 (verified extent from known object size), 03:120.
`evidence` `global_size6_len2` (declared 6-byte global, i32 element, claimed length 2) → **ACCEPT**; `global_size6_len2` would never be caught by any length. `stack_empty_elem_1000` (zero-size element type, claimed length 1000) → **ACCEPT**. `global_size0_len1` → THROW `extent length mismatch`, so a zero-sized declared global is rejected for every access. Arithmetic itself is unsigned-clean (uint64 `%` and `/`), no signedness bug found.
`required fix` When the origin is Global and `element.size > 0` and `symbol->size % element.size != 0`, reject with a distinct diagnostic ("SSA global size is not a multiple of the element size"): a malformed object size must not silently disable the check. Handle the zero-size-element case explicitly (document that the extent is unbounded, or reject a zero-size element in `element.addr`).
`acceptance check` Fixture with size 6/i32 throws the new diagnostic; zero-size-element case has a fixture pinning the chosen behaviour.

### F4 — MINOR — same-kind origin disagreement is untested; only the carrier-vs-carrier fixture exists
`file:line` tests/unit/ssa_ir_test.cpp:2829-2905 (only fixture), src/ssa/typed.cpp:952-961.
`spec` OWNER_DECISION §4, BLOCKER_DESIGN §1.2/§1.6.
`evidence` M4 (delete `require(!entry->second.ambiguous, …)` at 1086-1087) reds the suite via `no throw: element_addr_ambiguous_origin`, so the require is load-bearing — but the fixture merges two *different* carrier ids and the diagnostic path it would otherwise hit is carrier mismatch. My probe `select_stack_stack_1` (two distinct `stack.addr` allocation ids merged by select) throws `SSA element address origin is ambiguous` at baseline and is **ACCEPT** under M4; no suite fixture covers that path.
`required fix` Add a fixture merging two `stack.addr` allocations (and optionally two `global.addr` symbols) through select/phi, expecting `SSA element address origin is ambiguous`.
`acceptance check` Fixture red under M4; green at baseline.

### F5 — MINOR — stack extent is 1 element by construction; report claim of allocation-based layout is inaccurate
`file:line` src/ssa/typed.cpp:1089-1101 with the type rule at 1516-1524; claim in reports/m8/FIXES_CODE_ROUND_16.md ("stack.addr uses its allocation's pointee layout").
`spec` 03:117, OWNER_DECISION §1/§3, BLOCKER_DESIGN §1.2/§8 (allocation identity opaque, verifier cannot check it).
`evidence` The ElementAddr type rule forces base pointee == element pointee, so `placed` at 1089 is the element type and `extent_elements(layoutOf(placed), element)` at 1101 is identically 1 for every non-zero-size element type; `Instruction::allocation` is used only as an identity. Probes: `stack_alloc4_len1` ACCEPT and `stack_alloc99_len1` (allocation id 99) ACCEPT; `stack_len2` THROW. So the check is a real "length == 1" constraint, but it does not read any allocation size and cannot enforce more.
`required fix` Correct the report to state that the stack extent is one element by the type rule (allocation id is opaque per §1.2), or introduce allocation size metadata if multi-element stack objects are intended; keep the code comment at 929-932 truthful.
`acceptance check` Report text matches behaviour; if size metadata is added, a `stack.addr` with a 2-element allocation and proof length 2 must be accepted and length 3 rejected.

## Evidence run (independent)

- Integrity: `sha256sum -c reports/m8/M8.diff.sha256` → OK; recomputed worktree diff hash matches `c0e73fc7…`; HEAD `36e4df34…`.
- Read in full: reports/m8/{CODE_REVIEW_REQUEST.md, OWNER_DECISION_EXTENTS.md, FIXES_CODE_ROUND_16.md, REVIEW_CODE_ROUND_15.md, BLOCKER_DESIGN.md §1/§8, checks.tsv, test_counts.tsv, run_checks.sh}, spec 03 lines 54-141/207-215, SCOPE.md 511-524, include/langc/ssa/typed_ir.h, src/ssa/typed.cpp (origin fixpoint, extent block, type rules, `fromSsa`), tests/unit/ssa_ir_test.cpp (helpers, ambiguity and extent fixtures).
- Baseline: scratch copy of the tree, `cmake --preset debug` + `cmake --build build/debug --target langc_ssa_ir_tests -j14` → rc 0; `./build/debug/langc_ssa_ir_tests` → **rc 0**; 16-case provenance probe → `FAILURES 0` (results listed under F1/F3/F5); second carrier/global probe → 2/2 expected.
- Mutations (each in a throwaway copy, `typed.cpp` restored between runs):
  - M1 disable extent-length require → suite **134** `no throw: stack_extent_oversized`; probe stack_len2/global_size4_len2 ACCEPT. Load-bearing.
  - M2 disable Stack branch → suite **134** same; probe stack_len2 ACCEPT, global rule still active. Load-bearing.
  - M3 remove Global branch incl. symbol require → suite **134** `no throw: global_extent_unknown_symbol`; probe undeclared global ACCEPT. Load-bearing.
  - M4 remove ambiguity require → suite **134** `no throw: element_addr_ambiguous_origin`; probe `select_stack_stack_1` ACCEPT. Load-bearing (see F4 for coverage gap).
  - M5 remove only the global extent computation → **suite rc 0, green**; probe global_size4_len2 ACCEPT (F2).
- Positive fixtures do prove acceptance: stack/global/carrier positives all pass at baseline and only the negative variants throw; the checks.tsv/test_counts.tsv records (78 PASS/0 FAIL, 9×19) are consistent with the frozen diff, but they do not exercise F2's rule (M5).

No repository files were modified; all probes, copies and mutants lived in ephemeral scratch under `/home/debianuser`.

Skipped: I did not rebuild all nine evidence configurations or re-run `run_checks.sh` (relied on the recorded tsv/logs plus a fresh debug build), and did not audit reports/m8/logs/* line-by-line. Risk: F2 shows the gate can pass a core round-16 rule while it is entirely absent, so the asan/ubsan/release legs may hide similar gaps.
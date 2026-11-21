## M8 round-12 code review — verdict

```text
MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 3  MINOR: 1
FINDINGS: R12-F1 typed.cpp:931-938; R12-F2 typed.cpp:931-938/987-994 + :1376-1388/:1352-1358/:612; R12-F3 typed.cpp:934; R12-F4 typed.cpp:989-990
EVIDENCE: reports/m8/CODE_REVIEW_REQUEST.md, M8.diff.sha256, REVIEW_CODE_ROUND_11.md, FIXES_CODE_ROUND_12.md, BLOCKER_DESIGN.md §8, OWNER_BLOCKER_ROUND_7.md, checks.tsv, test_counts.tsv, run_checks.sh; scratch probes/mutations under /home/debianuser/.m8 (re-run in one shell call; no repo writes)
```

Integrity: `sha256sum -c reports/m8/M8.diff.sha256` → `reports/m8/M8.diff: OK`; recomputed worktree hash (`git diff HEAD -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/M8.diff.sha256' | sha256sum`) = `c5315277862f4c66885b99e25382fc05753cf1d2844a6dd1ece438406ed9d002`, matching the recorded value. Round-11 F2/F3 are genuinely fixed; F1's round-11 probes are rejected, but the propagation is order-dependent and still bypassable.

### R12-F1 — MAJOR: carrier propagation is single-pass and order-dependent (round-11 F1 not fully fixed)

`/home/debianuser/projects/compiler/src/ssa/typed.cpp:931-938` builds `pointer_carrier` in one vector-order pass with no fixpoint/RPO. A **valid** inner `element.addr` (proof index 0/length 1) whose base is defined in a block with a higher vector index than the projection is not recorded; an outer `element.addr` on that result with proof index 999/length 1000 is then untracked and **accepted**.

- Probe (`order_chain`, all four approved hops only): block0 `fatref.make` + `bounds.check(0,1)` guard0 success 2; block2 `fatref.data`; block1 `element.addr(raw,0,proof0)` + `bounds.check(999,1000)` guard1 success 4; block4 `element.addr(inner,999,proof1)` → **ACCEPT**.
- Ordered control (same chain, blocks 1→2→4): **REJECT: SSA element address length mismatch**.
- Instrumented scratch build confirmed the final map held only `raw`; `inner` was never recorded.

Spec: `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:120` (exact matching proof), `:71` (no element address without the proof), `SCOPE.md:514-517`; design claim `reports/m8/BLOCKER_DESIGN.md` §8 "The origin propagates through `element.addr`, … so chained projections stay bound".

Required fix: iterate the provenance computation to a fixpoint (bounded by value/instruction count, with carrier-conflict rejection), or process in dominator/RPO order; do not rely on `function.blocks` order.
Acceptance: `order_chain` rejected with a carrier/length diagnostic; ordered control rejected; fixture for defined-later/used-earlier chain; deleting the fixpoint turns the suite red. Verified that deleting the whole propagation block does redden the suite (M1: rc 134, `no throw: element_addr_offset_chain`), so the new direct-chain fixtures are pinned.

### R12-F2 — MAJOR: carrier origin escapes through other pointer projections (`field.addr`, `select`, `phi`)

The whitelist at `src/ssa/typed.cpp:931-938` covers only the four round-11 ops. Probe results against the exact sources (all overlong proof 999/1000 on a 1-element carrier, all **ACCEPT**):

- `data → field.addr(Pair64,0) → element.addr` — `/home/debianuser/projects/compiler/src/ssa/typed.cpp:1376-1388`; control without `field.addr` **REJECT: length mismatch**.
- `data → select(cond, raw, raw) → element.addr` — `src/ssa/typed.cpp:1352-1358`.
- `data → phi → element.addr` — `src/ssa/typed.cpp:612` (`isScalar` admits pointers; no carrier requirement).

Spec: `03_IR…:120`, `:131` (`field.addr` is a safe, provenance-preserving projection), `:215`; design §8 binds any base that "came from `fatref.data`/`slice.element.addr`" to the carrier. Note: `ptr.reinterpret.unsafe` and ptr↔int also accept the overlong proof in my probe, but `03_IR…:104-106` explicitly says unsafe forms yield no provenance guarantee, so I do **not** count those as defects here. `field.addr` is safe and `select`/`phi` are not disclaimed.

Required fix: propagate through `field.addr` (same carrier); for pointer `phi`/`select` merge incoming carriers — equal carrier propagates, differing/ambiguous carrier must either be rejected at the merge or make `element.addr` reject when the base may be carrier-derived (conservative reject consistent with §8's documented false rejects). If the implementer believes phi/select must remain permissive, that is an owner scope/semantic question — but the `field.addr` escape is a plain defect.
Acceptance: `field_chain`, `phi_chain`, `select_chain` rejected with carrier/length diagnostics; `direct_valid` still accepted; new fixtures; deleting the new propagation turns the suite red.

### R12-F3 — MAJOR (new in this diff): null-reference UB on operand-less pointer instructions

`src/ssa/typed.cpp:934` evaluates `inst.operands[0]` in the new propagation block before any arity check; the structural checks for `ElementAddr`/`PtrQualify`/`RefToRaw`/`PtrOffsetUnsafe` run later (`:1063+`). A malformed `ElementAddr` with one result and **zero operands** reaches it.

- Probe `empty_operand`: debug build rejects later (`SSA element address lacks bounds proof`); UBSAN build reports
  `stl_vector.h:1150:9: runtime error: reference binding to null pointer of type 'const value_type' (aka 'const unsigned int')` at `src/ssa/typed.cpp:934`, rc 1.
- Same shape applies to `PtrQualify`, `RefToRaw`, `PtrOffsetUnsafe` (all index `operands[0]` behind only a `results.size()==1` guard).

This is a verifier-crash/UB class defect (same class as round-11 F2) newly introduced by the round-12 propagation. Spec/gate: `SCOPE.md:514-517` requires the complete verifier to reject malformed typed IR; `03_IR…:120` defines the required operand shape.

Required fix: check `inst.operands.size() == 1` (or `!inst.operands.empty()`) before reading `operands[0]` in the propagation block, leaving arity diagnostics to the existing structural checks.
Acceptance: zero-operand `ElementAddr`/`PtrQualify`/`RefToRaw`/`PtrOffsetUnsafe` fixtures produce a normal diagnostic with rc 0 under debug/ASAN/UBSAN, no sanitizer report; add to the suite.

### R12-F4 — MINOR: `carrier mismatch` require is not pinned by the suite

Deleting `require(proof->carrier == entry->second, …)` at `src/ssa/typed.cpp:989-990` leaves the whole `langc_ssa_ir_tests` suite **green** (mutation M3, rc 0). The new fixtures all use carrier 0, so the length require or a crash fires first; no fixture exercises a tracked base whose proof names a *different existing* carrier with an equal length.

Required fix: fixture with two carriers (carrier 0 length 1, carrier 1 length 1), `fatref.data` of carrier 0, proof carrier 1; expect `"SSA element address carrier mismatch"`.
Acceptance: deleting the require makes the fixture fail (`no throw`) and the suite red.

### Round-11 fixes verified

- **F1 (round-11 probes):** valid direct projection accepted; `nested_chain`, `offset_chain` and overlong direct all rejected with `SSA element address length mismatch`. Deleting the propagation block reddens the suite (M1 rc 134). Order/field/phi/select escapes above remain.
- **F2:** `carrier_oob` probe (`FatrefData` carrier 999, empty table) rejects with `SSA element address carrier id out of range` under debug and ASAN; reverting `findCarrier` to `function.fat_carriers[entry->second]` (M4) gives SIGSEGV rc 139 on the committed fixture — the fixture genuinely pins the guard.
- **F3:** `element_addr_carrier_length` uses `fatref.make`; deleting the length require (M2) yields rc 134, `no throw: element_addr_carrier_length` — the length require is pinned.

Baseline `build/debug/langc_ssa_ir_tests` rc 0. I did not re-run all 78 checks in `run_checks.sh`; the recorded `checks.tsv`/`test_counts.tsv` (78 PASS, 9×19/19) are consistent with the artifacts, and the targeted suite/mutation/probe runs above are the independent evidence.

The slice/string source-extent gap (`reports/m8/OWNER_BLOCKER_ROUND_7.md`) remains the owner's open decision and is not re-litigated or counted here; this verdict is NEEDS_CHANGES on ordinary in-scope defects.
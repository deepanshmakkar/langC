**VERDICT: NEEDS_CHANGES** — CRITICAL 0 / MAJOR 1 / MINOR 3

Integrity re-verified: `reports/m8/M8.diff.sha256` OK; recomputed `git diff HEAD` hash = `3b121e57…9dc5`, matching the recorded value.

## Findings

**F1 — MAJOR — proof loop reads operands before arity validation (UB on malformed IR)**
- `src/ssa/typed.cpp:1034` (`proof->index == inst.operands[1]`) and `src/ssa/typed.cpp:1037` (`pointer_carrier.find(inst.operands[0])`) execute before the structural checks that require exactly two operands at `src/ssa/typed.cpp:1442` (ElementAddr) and `:1452` (SliceElementAddr).
- The round-13 guard at `src/ssa/typed.cpp:960` (`results.size() != 1 || inst.operands.empty()`) protects only the carrier-propagation loop, not this proof loop.
- Evidence (asan-ubsan probe, valid proof id `0`):
  - zero-operand ElementAddr → `stl_vector.h:1150:34: runtime error: applying non-zero offset 4 to null pointer`, rc 1;
  - zero-operand SliceElementAddr → same null-pointer UBSAN, rc 1;
  - one-operand ElementAddr → ASAN abort (operands[1] out of bounds), rc 1;
  - mutation M7 (remove `|| inst.operands.empty()`) → suite rc 1, `stl_vector.h:1150:9: runtime error: reference binding to null pointer of type 'const value_type' (aka 'const unsigned int')`.
- Spec: `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:131` (element.addr requires matching BoundsProofId), `:62`; scope requires a complete verifier (`SCOPE.md:511-524`).
- Fix: validate `inst.operands.size() == 2` (and result shape) before `:1028-1047`, or use a checked operand accessor; add 0- and 1-operand fixtures **with a valid proof** for both opcodes.
- Acceptance: sanitizer suites green; those fixtures reject with a diagnostic (`SSA element address malformed` / `SSA operand count mismatch`) and no sanitizer report; deleting the hoisted check reddens the suite.

**F2 — MINOR — the new arity fixture does not exercise the guarded path**
- `tests/unit/ssa_ir_test.cpp:2906-2914` never sets `.proof`/`.base_token`, so it exits at `src/ssa/typed.cpp:1029` with “SSA element address lacks bounds proof” — before the guard read and before F1's unguarded reads. Without a sanitizer this fixture does not pin the guard at all, and it cannot expose F1.
- Fix: add malformed-arity cases with a valid proof; acceptance per F1.

**F3 — MINOR — mutation gaps for ElementAddr/SliceElementAddr origin propagation**
- M8 (remove `case Opcode::ElementAddr:` from propagation) → suite rc 0 green.
- M9 (remove `case Opcode::SliceElementAddr:` from propagation) → suite rc 0 green.
- The R12-F1 chain is currently pinned only indirectly (`element_addr_offset_chain` under M1), and slice-element-origin propagation has no committed fixture. My independent `chain_overlong` probe would catch M8; the suite does not.
- Fix: add a defined-later direct element.addr chain fixture and a slice.element.addr-base fixture; acceptance: removing each case reddens.

**F4 — MINOR — evidence/report accuracy**
- `reports/m8/CODE_REVIEW_REQUEST.md:7-8` says reviews 1..7 with “round 7 is the current source of findings”; the current round is 12/13.
- `reports/m8/FIXES_CODE_ROUND_13.md:28-29` claims deleting the carrier check yields a length error; with both carriers length 1, disabling it makes the fixture **accept** (M6b: `no throw: element_addr_carrier_mismatch`).
- Fix: correct both statements; acceptance: text matches observed diagnostics.

## Checks that passed
- Fixpoint/carrier origin: `chain_overlong` → `SSA element address length mismatch`; `chain_valid` → ACCEPT; `field_later_overlong` and `select_later_overlong` → length mismatch (defined-later chains work).
- Ambiguity/mismatch behavior: M5b → `unexpected diagnostic … expected 'carrier origin is ambiguous', got 'SSA element address carrier mismatch'`; M6b → `no throw: element_addr_carrier_mismatch`.
- M1 (`rounds = 1`) → rc 134 `no throw: element_addr_offset_chain`; M2 (no FieldAddr) → `element_addr_field_chain`; M3 (no Select) → `element_addr_select_chain`; M4 (no phi) → `element_addr_order_chain`.
- Baseline debug `langc_ssa_ir_tests` rc 0; recorded 78 PASS/0 FAIL and 9×19/19 remain consistent with the sources.

Observation, not counted: `additive_2+3_len4` (carrier len 4, element at 2, then at 3, proof length 4) is ACCEPTED — consistent with BLOCKER_DESIGN §8 “the offset amount itself is not bounded by this IR”, but it deserves an explicit fixture/comment if intentional.

The slice/string source-extent decision (`reports/m8/OWNER_BLOCKER_ROUND_7.md`) remains a separate open owner blocker; I did not re-judge it. No repository files were modified.

Skipped/didn’t check: full 9-config/format/tidy/contract rerun (relied on recorded evidence and targeted builds); no fuzzing. Risk: F1 requires malformed IR plus a valid proof to trigger, but the verifier is the trust boundary, so it is still a real robustness bug.
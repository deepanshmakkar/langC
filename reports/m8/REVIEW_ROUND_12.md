I'll start by reviewing the required documents and verifying the artifact identity.Identity of the artifact hash checks out. Let me verify the diff matches the working tree, then read the docs.Identity verified: regenerated staged diff (excluding the artifact and its hash file) is byte-identical, sha256 `e96ba18...`, 444661 bytes. Now the scope amendment and spec.**MILESTONE: M8**
**VERDICT: NEEDS_CHANGES**
**CRITICAL: 2  MAJOR: 5  MINOR: 1**

```text
FINDINGS: C1,C2,C3,M1,M2,M3,M4,N1
EVIDENCE: reports/m8/M8.diff + reports/m8/checks.tsv + reports/m8/test_counts.tsv
          + reports/m8/REVIEW_ROUND_10.md + reports/m8/FIXES_ROUND_13.md
          + targeted probes (outputs below)
```

## Identity / scope

- Base `36e4df34f662`; recomputed staged diff (excluding the staged `M8.diff` and `diff.sha256` artifacts) is `e96ba18b42a8d9bdaf0cc884e431deaac9474b10a06b69a7e28af2b8e049e6da`, exactly matching `reports/m8/M8.diff`.
- `git status --porcelain` shows only the implementer's staged M8 files; no untracked files. Reviewer made no repository edits.
- Full 9-config gate was **not** rerun; I used `reports/m8/checks.tsv` (78/78), `reports/m8/run_checks.out` (0 failures), and `reports/m8/test_counts.tsv` (9 configs × 19/19), then probed the uncovered paths.

## Findings

**C1 — CRITICAL — same-block “later make” accepted.**
`src/ssa/typed.cpp:1537-1549` scans every instruction in dominating blocks with no intra-block order; `src/ssa/typed.cpp:1593` accepts on block dominance alone. Probe `enum_later_make_same_block ACCEPT`: payload executes first, `enum.make` follows in the same block. The payload reads uninitialized enum storage; with a pointer-typed payload this becomes an arbitrary-pointer read. Spec 03:121; SCOPE.md:524. Fix: require the matching maker’s instruction index to precede the payload, including tag/compare ordering. Acceptance: later-make probe rejects; make-before-payload accepts.

**C2 — CRITICAL — enum proofs survive aliasing/unknown writes.**
`src/ssa/typed.cpp:1517-1600` only searches for `EnumMake`; it never invalidates proofs on `Store`, `Memcpy`, `Memmove`, `Memset`, `AggregateMake`, or unknown calls. Probe `enum_proof_reuse_after_memcpy ACCEPT`: payload, `memcpy` over the enum storage, payload again with the same proof. This can turn an initialized variant into attacker-controlled bytes; a pointer-typed field then loads as an arbitrary pointer. Spec 03:128-130; SCOPE.md:524. Fix: per-block enum-slot proof state with fixed-point transfer, cleared by may-alias/unknown writes. Acceptance: reuse-after-memcpy rejects; unmutated reuse accepts.

**C3 — MAJOR — payload accepted off the comparison’s success edge.**
`src/ssa/typed.cpp:1564-1568` checks only that the compare block’s `true_target` is the payload block; `src/ssa/typed.cpp:1593-1594` then checks block dominance, not edge dominance. It never requires the payload block’s only predecessor to be that true edge. Probe `enum_off_success_edge_join ACCEPT`: B0 `cond_br` → B1/B2; B2 `cond_br` → B1/B3; payload v0 in B1 with two predecessors. Spec 03:114-116; SCOPE.md:524. This violates the mandatory successful-edge rule. It is a proof-validity defect, not by itself a type confusion: the selected field is still initialized by the matching make. Fix: require unique-predecessor true edge / edge-dominance. Acceptance: off-edge probe rejects; valid true-edge probe accepts.

**M1 — MAJOR — `enum.make` tag operand not tied to `inst.variant`.**
`src/ssa/typed.cpp:1464-1471` requires only that operand 1 is `U32`; it never requires `Iconst == inst.variant`. Probe `enum_dynamic_tag_bypass ACCEPT`: make uses a `u32` parameter as the tag, `inst.variant=0`; the tag can be 1 while field 0 is selected. `reports/m8/FIXES_ROUND_9.md:5` calls this operand the tag. Spec 03:114; SCOPE.md:524. Fix: require `Iconst(inst.variant)` (or remove the tag operand / prove agreement). Acceptance: tag=1, variant=0 rejects; tag=variant accepts.

**M2 — MAJOR — aggregate copy/move has no alias, overlap, freshness, or ownership check.**
`src/ssa/typed.cpp:1453-1462` rejects only identical `ValueIds`. Probe `aggregate_copy_aliased_reinterpret ACCEPT`: `PtrReinterpretUnsafe` produces a distinct value for the same address, then `AggregateCopy {base, cast}` is accepted. Copy vs move is not distinguished; destination initialization and source ownership are not checked. Spec 03:100-103 and §6. Fix: canonicalize pointer casts, prove non-overlap, enforce source `Copy`/fresh destination/ownership transfer. Acceptance: aliased-overlap probe rejects; disjoint valid copy accepts.

**M3 — MAJOR — `renameValues` leaves stale cross-block and debug uses.**
`src/ssa/typed.cpp:1800-1840` only rewrites blocks that contain a definition on the no-phi path; `src/ssa/typed.cpp:2049-2071` calls that construction and verifies. Probe `rename_seq_cross_block`: B2’s `IaddWrap` operand and `DbgValue` operand remain the old `d0` (0) instead of `d1` (1); `verify` returns PASS. SCOPE.md:525 requires rewriting instructions, terminators, edge-indexed phi inputs, and debug references. Spec 03:323-329. Fix: dominator-tree renaming over all dominated uses/terminators/edge phis/debug operands. Acceptance: probe reports `add_operand=1 dbg_operand=1`; stale uses are rejected.

**M4 — MAJOR — gate evidence does not exercise the new checks.**
`tests/unit/ssa_ir_test.cpp:477-595` is the only catalogue for the remaining opcode families. `:549` puts `AggregateCopy {base,base}` in the catalogue; `:553` uses `EnumMake {base}` (malformed by construction); `:561` uses `EnumPayload` with no proof; `:573-590` then forces `MayTrap` on `PtrReinterpretUnsafe`/`PtrToIntUnsafe`/`IntToPtrUnsafe`/`PtrOffsetUnsafe`, which expect `Effect::None` at `src/ssa/typed.cpp:94-142`, so the asserted throw is guaranteed by effect mismatch regardless of the aggregate/enum checks. There is no isolated positive/negative enum proof test, no aggregate alias/ownership test, and no `renameValues`/`constructSsa` test. Spec 08:64-68; AGENTS.md required loop step 2. Fix: add isolated tests for C1-C3/M1-M3. Acceptance: new negative tests fail the current code and pass after the fixes.

**N1 — MINOR — valid rewrite-back IR over-rejected.**
`src/ssa/typed.cpp:1538-1547` sets `invalidated` on any dominating different-variant `EnumMake`, even when a later matching make exists; `:1593` then rejects. This is safe-direction incompleteness, not unsoundness. Fix: use the most recent dominating make. Acceptance: different-variant make followed by matching make accepts.

## Probe results

| Probe | Result | Assessment |
|---|---|---|
| valid enum proof, guard value + true edge | ACCEPT | correct |
| forged predicate `Ne` | REJECT | correct |
| off success edge / join | ACCEPT | **invalid accepted (C3)** |
| dynamic tag (make tag=1, variant=0) | ACCEPT | **invalid accepted (M1/C3)** |
| later make in same block | ACCEPT | **invalid accepted (C1)** |
| proof reuse after `memcpy` | ACCEPT | **invalid accepted (C2)** |
| aggregate identical operands | REJECT | correct |
| aggregate aliased via reinterpret | ACCEPT | **invalid accepted (M2)** |
| sequential no-phi rename | stale `d0`, verify PASS | **miscompile (M3)** |
| diamond phi incoming | 1 phi / 2 incoming, PASS | correct |
| loop phi incoming | 1 phi / 2 incoming, PASS | correct |
| FatRef value `ret` | REJECT | correct |
| FatRef hidden sret | ACCEPT | correct |
| bounds bypass into success | REJECT | correct (ordinary dominance) |

Probes were run under `/home/debianuser/review_scratch` and `/dev/shm`; both are per-call sandboxes and were wiped between tool calls, so the source is not persisted. Reproduction command: `clang++ -I include -std=c++20 -g probe.cpp build/debug/liblangc_ssa.a`. No owner decision is required; all findings are in-scope implementation/evidence defects.
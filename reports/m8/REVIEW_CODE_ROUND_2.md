I'll start by verifying the diff hash and reading the review request context.**MILESTONE:** M8
**VERDICT:** NEEDS_CHANGES
**CRITICAL:** 1  **MAJOR:** 0  **MINOR:** 2
**FINDINGS:** C4 `src/ssa/provenance.cpp:744`; m3 `tests/unit/ssa_ir_test.cpp:590`; m4 `tests/unit/ssa_ir_test.cpp:913`
**EVIDENCE:** `reports/m8/M8.diff` (sha256 `6a4056c9…80ea`), `reports/m8/REVIEW_CODE_ROUND_1.md`, `reports/m8/checks.tsv`, `reports/m8/test_counts.tsv`, H1 probe (accepted), debug + ASan `langc_ssa_ir_tests` exit 0

---

## 1. Scope and hash

- Staged diff hash: `git diff --cached | sha256sum` → `6a4056c9187528e832f448df611f318c97f31a5d6ac9a587680e192c124280ea`, exactly matching `reports/m8/M8.diff.sha256`. 178 files, +10374/−2; `reports/m8/M8.diff` excludes itself, so the staged diff is the reviewed diff.
- No `spec/` edits; `SCOPE.md` change is the approved M8 amendment (`SCOPE.md:511-524`). No source semantics or frontend expansion. M8 remains at the IR/model boundary. No owner decision is needed: C4 is an ordinary soundness defect.

## 2. Round-1 fixes verified

- **C1 FIXED.** `scanClean`'s dynamic clause now includes all four conditions (`src/ssa/provenance.cpp:734-737`). The `scanned` test (`tests/unit/ssa_ir_test.cpp:807-840`, dynamic memset between tag read and compare, same stack root) throws; H2 probe with a Symbolic writer throws `SSA enum.payload tag guard is invalidated before the payload`.
- **C2 FIXED (code).** `apply`'s dynamic branch has `!has_dynamic_root || dynamic_root.kind == Symbolic || key.root.kind == Symbolic || key.root == dynamic_root` (`src/ssa/provenance.cpp:493-495`); `symbolic` test (`tests/unit/ssa_ir_test.cpp:842-863`) throws. Caveat: the scanClean dynamic clause's `key.root.kind == Symbolic` sub-case has no repository test; only the probe covers it. C4's acceptance adds it.
- **C3 FIXED (arithmetic).** `extendSigned` (`src/ssa/provenance.cpp:292-320`) zero-extends U8/U32/Char and sign-extends only I32; typed.cpp still accepts any `isInteger` delta (`src/ssa/typed.cpp:1390-1398`), which is now sound. `narrow` (`tests/unit/ssa_ir_test.cpp:913-948`, U8 255 → +2040 aliasing field 255) throws. I32 remains signed; no residual sign-extension or unsound offset found.
- **M1 FIXED.** `EnumPayload` checks `operands.size() == 1` before use and `inst.variant < fields.size()` before indexing (`src/ssa/typed.cpp:1583-1610`); all `fields[` sites are guarded. `bad_variant` and `extra_operand` (`tests/unit/ssa_ir_test.cpp:949-958`) throw; ASan/debug 19/19 pass.
- **m1 PARTIAL.** C1/C2/C3/M1 are pinned; positive disjoint `aggregate.copy` (`copied`, `:867-890`) and same-slot `memmove` (`moved_overlapping`, `:892-909`) pass. Remaining gaps are m3/m4/C4 below.

## 3. Findings

### C4 — CRITICAL — unknown-offset write ranges do not dirty a Symbolic key in `scanClean`
- **Location:** `src/ssa/provenance.cpp:744` (the `else if` in `dirty`); correct rule in `overlaps` at `src/ssa/provenance.cpp:449-466`; unknown ranges produced by `writesOf` at `src/ssa/provenance.cpp:370`, `:394`, `:421`.
- **Spec:** `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:207-215` (“Unknown pointers, dynamic indices, dereferences and foreign pointers may alias. Unsafe pointer provenance is not guessed. If proof is absent, assume aliasing.”), `:62`, `:116` (dominating matching variant proof), `SCOPE.md:520-521` (aliasing mutations invalidate); `reports/m8/BLOCKER_DESIGN.md` §3 (symbolic and non-symbolic roots may alias) and §5.4 (scan must reject any write that may alias the key).
- **Evidence/counterexample:** probe accepted the following IR (`H1_static_unknown_range rejected=0`):
  - function `(pkey: ptr<Choice>, idx: usize)`, `Choice { I32, Unit }`;
  - `enum.make(pkey, 0, 7)`; `tag = enum.tag(pkey)` (read before the write);
  - `g = global.addr<Pair>(symbol)`; `q = ptr.offset.unsafe(g, idx)` — non-constant delta, so provenance is `{root Global, known=false}`;
  - `f = field.addr(q, 0)`; `store(f, 7)` — an `AccessRange {root Global, known=false, size 4}` **between the tag read and the guard compare**;
  - `expected = iconst 0`; `cond = icmp eq(tag, expected)`; `condbr cond, block1, block2`;
  - block1: `enum.payload(pkey, 0)` with `BoundsProof{0, cond, block0, pkey, …, enum_variant=true, variant=0}`.
  - The verifier accepted (`rejected=0`). `dirty`’s unknown branch returns true only for `range.root.kind == Symbolic || range.root == key.root`; it omits `key.root.kind == Symbolic`, although `range.root` (Global) may alias the symbolic parameter `pkey`. The stale tag read therefore proves variant 0 after a possible aliasing write, and the payload pointer can point at another variant’s bytes. The same happens with `r = ptr.reinterpret.unsafe<I32>(global.addr<Pair>(symbol)); store(r, 7)` and with a dynamic `element.addr` that carries a bounds proof — no unsafe-offset route is required beyond the already-supported unsafe ops.
- **Correction:** add the missing condition at `src/ssa/provenance.cpp:744`:
  ```cpp
  } else if (range.root.kind == Root::Kind::Symbolic ||
             range.root == key.root ||
             key.root.kind == Root::Kind::Symbolic) {
      return true;
  }
  ```
  Do not replace the branch with an unconditional `overlaps` call: a concrete-root unknown range should still not dirty an unrelated concrete root (avoid over-rejection).
- **Acceptance:** new fixture with the exact sequence throws `SSA enum.payload tag guard is invalidated before the payload`; a `ptr.reinterpret.unsafe` variant of the same fixture throws; a dynamic-count `Memset` between read and guard with a **Symbolic payload key** and a different allocation as writer throws (closes the C2 test gap); positive controls with the key in another Allocation and the write through a different Allocation/Global still verify; reverting the added condition makes the fixtures fail; `ctest -R ssa_ir` debug + ASan passes.

### m3 — MINOR — round-1 m2 still unresolved: opcode catalogue is one weak assert
- **Location:** `tests/unit/ssa_ir_test.cpp:590` (single `assert(threw)` at the end of `testRemainingOpcodeFamilies`, `:477-591`).
- **Spec/process:** round-1 m2 (`reports/m8/REVIEW_CODE_ROUND_1.md:48-53`); the test is the only broad opcode/effect catalogue.
- **Evidence:** the catalogue deliberately sets wrong effects (e.g. `PtrOffsetUnsafe`, `PtrReinterpretUnsafe`, `PtrToIntUnsafe`, `IntToPtrUnsafe` as `MayTrap` while `expectedEffects` is `None`) and asserts only that `verify` throws; no positive opcode form is verified, and failure of any single check is indistinguishable from the rest.
- **Correction:** verify a positive catalogue (expect no throw), then assert each negative individually with its intended diagnostic (or split per opcode family).
- **Acceptance:** positive catalogue verifies; each negative throws for its own reason; removing an individual check fails a specific assertion.

### m4 — MINOR — C3 regression is pinned only for U8; I32 sign-extension untested
- **Location:** `tests/unit/ssa_ir_test.cpp:913-948` (`narrow`, U8 only); code under test `src/ssa/provenance.cpp:292-320`.
- **Spec:** round-1 C3 correction/acceptance (`reports/m8/REVIEW_CODE_ROUND_1.md:32-36`); user requirement “I32 remains signed.”
- **Evidence:** only the U8 branch is exercised. A regression that zero-extends I32 would pass all 19 tests. I inspected the current code: U8/U32 zero-extend, I32 sign-extends, Char is unreachable because `isInteger` (`src/ssa/typed.cpp:26-30`) excludes it — the fix is correct, but not pinned for I32.
- **Correction:** add an I32 `-1` fixture: base at `Choice` field 1 (offset 8), `ptr.offset.unsafe(base, iconst I32 -1)` → offset 0 = field 0; `enum.make` variant 0 at the computed pointer, tag/guard, `enum.make` variant 1 at field 0, `enum.payload` computed pointer → must throw. A U32 `0xFFFFFFFF` fixture is not a clean negative (zero-extension yields an out-of-bounds non-alias and the payload would be accepted), so U8 `narrow` remains the meaningful zero-extension pin.
- **Acceptance:** flipping the I32 branch to zero-extension makes the new fixture accept and fail; ctest passes.

## 4. Whole-diff review

No other unsound accept/reject or effect/operand mistake found:
- `EnumPayload` arity/range ordering, `EnumMake` variant/tag/operand checks, and all `fields[` indices are safe.
- `writesOf` models all writing opcodes; calls with `WriteMemory` are whole; `dynamic_count` kills all keys of a symbolic root.
- `disjointRanges` rejects unknown/ symbolic regions, so `memcpy`/`aggregate.copy`/`move` are conservative; dynamic-count `memcpy` is rejected at `src/ssa/provenance.cpp:912`.
- Tag guard shape, cross-block dominance, sole-predecessor payload block, same-key/type checks, and the Definite state check are all present; the `external` positive test (payload on a parameter without a local `enum.make`) is consistent with design §5.4.
- Descriptor-slot dataflow is conservative; bounds/enum proof separation is enforced; `fromSsa` is scalar-only and does not change source semantics.
- Scope: no spec or frontend edits; driver wiring verifies the adapted program; design gate PASS. No OWNER_BLOCKER.

## 5. Checks run

`sha256sum`/`git diff --cached` hash match; H1 probe (debug libs) accepted the counterexample; H2 probe rejected a Symbolic writer and accepted concrete-root controls; `./build/debug/langc_ssa_ir_tests` and `./build/asan/langc_ssa_ir_tests` exit 0. I did not re-run the full 9-config matrix; `reports/m8/checks.tsv` records it. `ctest` under `build/asan` could not write `Testing/Temporary/LastTest.log.tmp` (read-only filesystem), so binaries were run directly.

No repository file was modified. The implementer should save this result as `reports/m8/REVIEW_CODE_ROUND_2.md`.

Skipped: full 9-config rerun and a U32-specific negative fixture (not constructible as a clean in-bounds alias). Risk: C4 is a real unsound acceptance; all other round-1 fixes check out.
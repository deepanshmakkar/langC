I'll start by orienting myself in the repo and reading the review request and diff metadata.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 3  MAJOR: 1  MINOR: 2
FINDINGS: C1 src/ssa/provenance.cpp:729-742; C2 src/ssa/provenance.cpp:491-497; C3 src/ssa/provenance.cpp:294 + src/ssa/typed.cpp:1390-1399; M1 src/ssa/typed.cpp:1598-1606; m1 tests/unit/ssa_ir_test.cpp:791-813/549/551/722; m2 tests/unit/ssa_ir_test.cpp:590
EVIDENCE: reports/m8/M8.diff (sha256 `84460f515f9822f571d841df7f2b5c548891fab1f862c00320e9a351a12dd682`), reports/m8/checks.tsv, reports/m8/test_counts.tsv (19/19 across 9 configs), reports/m8/logs/; independent probes linked to build/debug/liblangc_ssa.a and an ASan build.

## C1 — CRITICAL: dynamic-count write between tag read and guard is invisible to the tag scan

- **file:line:** `src/ssa/provenance.cpp:729-742` (`dirty` inspects only `writes.whole` and `writes.ranges`), used by `scanClean` at `src/ssa/provenance.cpp:696`.
- **spec:** `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:62` (enum.payload proof), `03_IR_AND_OPTIMIZATION_SPEC.md:214-215` (unknown/dynamic writes may alias). Design: `reports/m8/BLOCKER_DESIGN.md:268-292` requires no aliasing write between the tag read and the true edge.
- **evidence/counterexample:** Probe p1 — block 0: `enum.make(slot,0,7)`, `enum.tag(slot)`, `memset(slot, 1, count_param)` (dynamic count), `icmp eq(tag,0)`, `cond_br true→1,false→2`; block 1: `enum.payload(slot,0)`. `verify(Function)` accepted it (`p1 rejected=0`). A dynamic-count `memset`/`memmove` produces `dynamic_count=true`, no `writes.ranges`, so `dirty` returns false, the edge refinement at `src/ssa/provenance.cpp:966-975` writes `in[1][key]=Definite{0}`, and the payload passes.
- **correction:** In `dirty`, treat `writes.dynamic_count` as dirty when the write may alias `key`: `!writes.has_dynamic_root || dynamic_root.kind == Symbolic || key.root.kind == Symbolic || key.root == dynamic_root`. This matches the dynamic kill predicate and the conservative alias rule.
- **acceptance:** p1 is rejected; a new fixture (`dynamic_memset_between_tag_and_guard`) throws; reverting the `dirty` change makes that fixture fail; `ctest -R ssa_ir` passes.

## C2 — CRITICAL: dynamic-count writes do not kill Symbolic-root keys

- **file:line:** `src/ssa/provenance.cpp:491-497` (dynamic branch kills only `key.root == dynamic_root`, or all keys only when the destination root is Symbolic).
- **spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:214-215`. Design: `reports/m8/BLOCKER_DESIGN.md:128-131` (“two symbolic roots, or a symbolic and a non-symbolic root, may alias”) and `:223-224` (dynamic-count kill rule).
- **evidence/counterexample:** Probe p3 — parameter `pkey: ptr<Choice>`, block 0 `enum.tag(pkey)` + guard, block 1 `memset(slot, 1, count_param)` (concrete `stack.addr` root) then `enum.payload(pkey,0)`. Accepted (`p3 rejected=0`). The key for `pkey` has root `Symbolic`; the dynamic write’s root is the `Allocation` for `slot`; the cell survives. Static `overlaps` (`src/ssa/provenance.cpp:448-467`) deliberately treats a Symbolic key as aliasing every root, so the dynamic path is inconsistent.
- **correction:** In the dynamic branch, also set `Unknown` for every key whose `root.kind == Symbolic` (and for any key not provably disjoint). The simplest sound rule: kill all keys when `!has_dynamic_root || dynamic_root.kind == Symbolic || key.root.kind == Symbolic || key.root == dynamic_root`.
- **acceptance:** p3 is rejected; a new fixture (`dynamic_memset_with_symbolic_enum_pointer`) throws; the existing external-parameter enum test still passes; no new over-rejection in `ctest -R ssa_ir`.

## C3 — CRITICAL: `ptr.offset.unsafe` accepts narrow integers and sign-extends unsigned deltas

- **file:line:** `src/ssa/provenance.cpp:294` (`extendSigned` treats `U8` as 8-bit signed and `U32`/`Char` as 32-bit signed) called at `src/ssa/provenance.cpp:213`; `src/ssa/typed.cpp:1390-1399` accepts any `isInteger` delta.
- **spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:131` (`ptr.offset.unsafe`: “raw pointer + isize element count”).
- **evidence/counterexample:** Probe p2 — `Big` aggregate of 300 `Choice` fields; `f0 = field.addr(base,0)`, `c8 = iconst u8 255`, `q = ptr.offset(f0, c8)`; `q` is modeled at offset `-8` (true `+2040`). `c64 = iconst usize 255`, `w = ptr.offset(f0, c64)` at `+2040`. `enum.make(w,0)`, `enum.tag(q)`, `enum.make(w,1)` (clobber), guard on `q`, payload on `q` — accepted (`p2 rejected=0`). The real clobber and the tag read are different objects by the model, so the scan misses the clobber and the payload reads an uninitialized/out-of-range enum.
- **correction:** Enforce the spec’s pointer-sized delta: require `operand_type(1).kind == Type::Kind::Usize` (or `U64` if that is the designated isize bit pattern). If narrow integer deltas are retained, zero-extend `U8`/`U32`/`Char` in `extendSigned` and sign-extend only signed types. Keep `I32` sign-extension only if the type is deliberately allowed.
- **acceptance:** p2 is rejected; new negative fixtures for `U8 255`, `U32 0xFFFFFFFF`, and a positive `Usize 255` that computes `+2040`; reverting the type/extension fix makes the negative fixture fail.

## M1 — MAJOR: `EnumPayload` indexes `fields[inst.variant]` without a range check; malformed IR crashes the verifier

- **file:line:** `src/ssa/typed.cpp:1598-1606`; the OOB occurs at `src/ssa/typed.cpp:1606` through `sameType` (`src/ssa/typed.cpp:230`).
- **spec:** `03_IR_AND_OPTIMIZATION_SPEC.md:232` (“Invalid operand counts/types/predicates” must be diagnosed), `03_IR_AND_OPTIMIZATION_SPEC.md:62`/`:116` (payload proof shape).
- **evidence/counterexample:** A copy of `tests/unit/ssa_ir_test.cpp` with `proof.variant = 99` and `BoundsProof{..., variant=99}` on a 2-field enum, built with `-fsanitize=address,undefined` against `build/asan/liblangc_ssa.a`, produced:
  `ERROR: AddressSanitizer: heap-buffer-overflow ... READ of size 1 ... sameType ... src/ssa/typed.cpp:230 ... verify ... src/ssa/typed.cpp:1606`.
  `unit_payload` is false via the short-circuit `inst.variant < fields.size()`, then the false branch evaluates `fields[inst.variant]`. `EnumPayload` also never checks `inst.operands.size() == 1`; extra operands are silently accepted.
- **correction:** Before `unit_payload`, reject `inst.variant >= enum_pointee.fields.size()` (message, e.g., `"SSA enum.payload variant out of range"`); require exactly one operand. Reuse the `EnumMake` range check pattern at `src/ssa/typed.cpp:1540-1544`.
- **acceptance:** The ASan variant-99 test throws and is caught, with no ASan report; a normal negative test for an out-of-range variant and a two-operand `EnumPayload` is added; `ctest -R ssa_ir` passes under both debug and ASan.

## m1 — MINOR: tests do not pin the three soundness fixes

- **file:line:** `tests/unit/ssa_ir_test.cpp:791-813` (dynamic memset is *after* the guard, so it tests `apply`, not the tag scan), `:549`/`:551` (only same-pointer `aggregate.copy`/`move`; both invalid), `:722` (only variant 0).
- **evidence:** No fixture for a dynamic write between the tag read and the guard (C1), a symbolic-root key with a dynamic concrete write (C2), a `U8`/`U32` delta (C3), an out-of-range payload variant (M1), a positive disjoint `aggregate.copy`/`move` or a positive overlapping `memmove`.
- **correction:** Add the p1/p2/p3 counterexamples as negative fixtures; add a positive disjoint aggregate copy/move and a positive same-buffer `memmove`; add variant-range and operand-count negatives.
- **acceptance:** Each new negative fixture fails when the corresponding fix is reverted; the positive fixtures pass; `test_counts.tsv` updated.

## m2 — MINOR: one `assert(threw)` covers the entire opcode catalogue

- **file:line:** `tests/unit/ssa_ir_test.cpp:590`.
- **evidence:** `testRemainingOpcodeFamilies` emits dozens of opcodes and then asserts only that *some* `verify` call threw; a regression in any earlier opcode or effect check can be masked by the later invalid case. This weakens the claimed 19/19 coverage.
- **correction:** Verify the positive catalogue separately (expect no throw), then assert each negative case individually with its intended diagnostic.
- **acceptance:** The positive catalogue passes; each negative case throws for its own reason; removing an individual check makes a specific assertion fail.

**Scope/spec check:** `include/langc/sema/hir.h:12` has only `I32, Bool, Unit, Never, Error`; `scalarFromSema` (`src/ssa/typed.cpp:2146`) covers all valid source kinds, and `src/driver/main.cpp:203-204` therefore does not regress scalar source programs. No source syntax/semantic/spec edit; M8 remains at the IR/model boundary per `SCOPE.md:511-524`. The implementation-vs-design deviations above are verifier defects, not owner decisions; no `OWNER_BLOCKER`.

Repo files unchanged. Probe and ASan sources/binaries were created only under `/home/debianuser/m8probe`; the review result must be saved by the implementer under `reports/m8/`.

Skipped: exhaustive line-by-line of the remaining test catalogue and the `fromSsa` adapter; risk: C1–C3 are unsound acceptances, so the verifier’s PASS cannot be trusted for enum-payload/provenance inputs until fixed, and M1 is a malformed-input crash.
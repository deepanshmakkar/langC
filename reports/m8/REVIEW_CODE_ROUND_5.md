I'll start by verifying the frozen diff integrity and reading the prior review state.## Verdict

```text
MILESTONE: M8        ROUND: 5
VERDICT: NEEDS_CHANGES
CRITICAL: 0   MAJOR: 3   MINOR: 5
FINDINGS: F1 provenance.cpp:948-964 (C1 dead+inverted transfer mode) · F2 unpinned checks (join 575, alignment 925, carrier 1040, typed.cpp:1334/1396-1406/1361) · F3 design §7 matrix + vacuous negatives (BLOCKER_DESIGN.md:351-430, ssa_ir_test.cpp:1337) · F4 m2 shapes · F5 M3 makes/insertvalue · F6 enum layout add · F7 M8.diff artifact · F8 comment/doc gaps
EVIDENCE: reports/m8/M8.diff (sha256 e06329f5…ff34 ✔), reports/m8/checks.tsv (0 FAIL), reports/m8/test_counts.tsv (9×19/19), build/debug/langc_ssa_ir_tests exit 0, 15 mutation builds + 2 instrumented probes (all run, not claimed)
```

## Inputs (verified, not read)

- `sha256sum reports/m8/M8.diff` = `e06329f5…ff34` ✔.
- `git status --porcelain`: M8 staged **plus** two unstaged report edits. `git diff HEAD | sha256sum` = `2b2dcffe…` ≠ frozen. `diff <(git diff HEAD) reports/m8/M8.diff` → only 3 hunks, all in `reports/m8/M8.diff.sha256` / `CODE_REVIEW_REQUEST.md` metadata; **every source hunk is byte-identical**, so the reviewed source == worktree source. `git diff HEAD` cannot be empty while M8 is uncommitted (request premise unsatisfiable, also round-4 m1).
- `git ls-files --error-unmatch reports/m8/M8.diff` → not tracked; `.git/info/exclude:28` contains `reports/m8/M8.diff`; the frozen copy embeds the stale hash `4dc3cfd3d7da…` while the worktree `.sha256` says `e06329f5…`.

## Round-4 status

| # | Status |
|---|---|
| C1 | **Partial.** Must-analysis over `(root,offset,16)`, intersection join, all `WriteMemory` kills, symbolic-key aliasing, `offset%8` all present. Copy/move transfer-mode validation is **dead code with inverted polarity** → F1. |
| M1 | **Fixed and pinned.** `enum_move` tags the source before `AggregateMove` (`tests/unit/ssa_ir_test.cpp:1313,1422-1445` region); deleting the propagation table write (`provenance.cpp:558`) makes the suite fail. |
| M2 | **Not fixed** → F3. |
| M3 | mem*/copy reject `containsFatRef` ✔, but the **destination**-side memcpy check and the `aggregate.make`/`insertvalue` side are untested/unfixed → F2, F5. |
| M4 | Shape checks present and complete (`typed.cpp:1391-1407`), but **zero tests pin any of them** → F2. |
| m1/m2 | Persist → F7, F4. |

## New independent analysis

No *reachable* soundness hole found in the current code. Checked and confirmed correct: range sizes are bytes everywhere (`memcpy` count vs `layout.size`, no element scaling); unknown provenance ⇒ `disjointRanges` false ⇒ memcpy/aggregate.copy rejected; symbolic roots alias everywhere; `scanClean` forward/backward sets and the read-block suffix rule cover writes in the guard block after the compare (dirty ⇒ no refine ⇒ reject); a write in the payload block is killed by `apply` before the cell lookup; refinement overwrites on the true edge only after the tag read is proven clean; `origin` chains only accept the source key that the guard actually cleans; descriptor kill covers `aggregate.make`/`enum.make`/`insertvalue`/`fatref.store`/all `mem*`/calls and unknown aliases; `AggregateMove` leaving the source enum `Definite` is design §5.2 (BLOCKER_DESIGN.md:216-241) and byte-safe.

---

## Findings

### F1 — MAJOR — C1 remainder: descriptor copy/move transfer metadata is unreachable, inverted, and untested
`src/ssa/provenance.cpp:948-964`; fields `include/langc/ssa/typed_ir.h:271-272,275`; spec `03_IR_AND_OPTIMIZATION_SPEC.md:124-128`.

Evidence: `copy_transfer`/`source_carrier`/`destination_carrier` appear **only** at `provenance.cpp:948-955` and `typed_ir.h:271-275` — no producer in `fromSsa`, no test sets them. The branch named *copy* erases the source carrier (`:952-960`) and emits "SSA **fatref.store move** metadata is malformed"; when the flag is false **nothing** is validated. Deleting the entire block (`MUT1`) leaves the suite green. So "fatref.store validates copy/move metadata" is satisfied only by unreachable code, and the first real producer will get move semantics on copies (over-rejection) and keep a moved-from source live (unsound vs `:128` "Moving an exclusive fat reference … invalidates the source slot").

Required fix: give the field unambiguous semantics (`copy_transfer == true` ⇒ source stays live; move ⇒ erase `source_carrier` entries **and** install/validate `destination_carrier`), validate `destination_carrier == inst.carrier` in both modes, and either wire a producer or delete the three fields plus the branch.

Acceptance: a fixture that sets `copy_transfer/source_carrier/destination_carrier` for a move (verify, source load afterwards rejected) and for a copy (verify, source load accepted); each must fail if the branch is removed or the polarity flipped.

### F2 — MAJOR — every round-4 *check* can be deleted without a single test failing
- `src/ssa/provenance.cpp:575` (join: `result[key] = unknownCell();`) — replace with "prefer Definite" (unsound merge) ⇒ **suite green** (MUT4).
- `src/ssa/provenance.cpp:1040` (`found->second != inst.carrier` dropped) ⇒ green (MUT7) — a mutable-carrier load from an immutable-carrier slot is currently rejected only by this untested line.
- `src/ssa/provenance.cpp:925` (`offset % 8`) ⇒ green (MUT6); with the typed layout every `FatRef` field is 8-aligned, so the check is defensive-only — say so or test it.
- `src/ssa/typed.cpp:1396` (indirect arity), `:1400-1403` (arg types), `:1406` (result type), `:1334-1337` (`fn.addr` result type) ⇒ all green (MUT20/21/22/25). Round-4 M4 has **no negative fixture at all**.
- `src/ssa/typed.cpp:1361` (memcpy destination `containsFatRef`) ⇒ green (MUT23) because the `memory` fixture only exercises the *source* side (both sides emit the same message, `ssa_ir_test.cpp:531-534`).

Required fix: one negative fixture per check (design §7 rows). Acceptance: each mutation above must turn the suite red.

### F3 — MAJOR — design §7 matrix is largely unimplemented and some negatives are vacuous
`reports/m8/BLOCKER_DESIGN.md:351-430`; `tests/unit/ssa_ir_test.cpp:103-112,319,710,1337`; spec `03:106,110`.

Evidence: `expectThrow` is still documented "Smoke coverage for opcode shape/effect handling only" and used bare at `:319` and `:710` (`testRemainingOpcodeFamilies` still ends in `assert(threw)` — M2 unchanged). The one merged-variant negative `enum_sibling` (`:1313-1337`) is rejected by the **proof shape**, not the merge: instrumented run prints `ENUM_SIBLING: SSA enum.payload block has bypass predecessors`. That is exactly why MUT4 (unsound join) survives.

Concrete missing rows that would let a bug pass: merged `v0`/`v1` with the guard block itself having two predecessors plus a dirty write (the shape that actually consults `joinStates`); `Definite` vs `NotWritten` merge; equal-size cross-type enum tag (`sameType(guard.enum_type,payload_type)` at `provenance.cpp:1209` is unpinned — MUT5 green, reachable via `PtrQualify`, which imposes no pointee restriction, `typed.cpp:1198-1204`); descriptor: load with a different carrier id, misaligned slot, `fatref.store` then a plain `store` byte-write, two adjacent descriptors; M1: `insertvalue`/`aggregate.make`/`fatref.store` killing an enum key, `memcpy` count 0, count `0x8000…` overflow, zero-count memcpy accepted; C2: unit-only enum, `*const` tag/payload, loop-header read block, back-edge `v1`, unreachable-block payload.

Required fix: implement the §7 rows (or amend the design with owner sign-off); replace every bare `expectThrow` with `expectThrowContaining` on the expected diagnostic.
Acceptance: `BLOCKER_DESIGN.md:351-430` traceable row-by-row to a named fixture; F2 mutations red.

### F4 — MINOR — m2 unfixed, plus two more weak shapes
`src/ssa/typed.cpp:1621-1636` (`SliceFromArray`, `StringLiteral` still `operands.size() >= 2`, no element/length/array-pointee check — `:131`); `:1582-1592` (`FatrefLoad`) and `:1595-1607` (`FatrefStore`) never compare the **slot's declared `FatRef` type** with the carrier. Sound today (the value is self-describing via `inst.carrier`), but it is a hole in the "typed pointer to descriptor slot" contract.
Required fix: check array pointee + constant `N` + `usize` length for `slice.from.array`; `sameType(inst.type->pointee, *carrier->element)` + mutability for load/store. Acceptance: negative fixture per check.

### F5 — MINOR — M3 remainder: descriptor-containing aggregates still writable via `aggregate.make`/`insertvalue`
`src/ssa/typed.cpp:1471-1487` (no `containsFatRef` on the pointee's fields), `:1502-1510`. Only `mem*`, `aggregate.copy/move` reject (round-4 M3 named "copies/**makes**"). Sound because descriptor state is cleared, but it bypasses the single validated write path of `03:126-128`, and no test exercises the `aggregate.make`/`insertvalue` kill. Required fix: either reject `containsFatRef` here too, or add the kill-path fixtures and a design note. Acceptance: fixture `fatref.store` → `insertvalue` → `fatref.load` ⇒ reject "uninitialized".

### F6 — MINOR — layout arithmetic inconsistency
`src/ssa/provenance.cpp:880-884`: `alignUp(payload_offset + max_payload, enum_align, size)` uses a raw `int64` addition while every other site (`:849-861`, struct fields, `apply`'s shifted key) uses `addOverflow`. A variant layout near `INT64_MAX` wraps before `alignUp` sees it. Required fix: `addOverflow(payload_offset, max_payload, sum)`. Acceptance: enum with a maximal-size payload field → `layout.known == false`, no wrap (or a comment proving the bound).

### F7 — MINOR — frozen-evidence integrity (m1)
`reports/m8/M8.diff` is git-ignored (`.git/info/exclude:28`), so the reviewed artifact is not in the change set; the frozen diff embeds a stale `M8.diff.sha256` (`4dc3cfd3…` vs current `e06329f5…`); `git diff HEAD` covers 181 files while the request assumes an empty worktree diff. Required fix: track the diff + hash file (or record them under `reports/m8/logs/gate/`), and state plainly that M8 is an uncommitted change set whose `git diff HEAD` is the source of the frozen artifact.

### F8 — MINOR — undocumented deliberate limits
(a) `provenance.cpp:534-559`: `AggregateMove` leaves the source enum cell `Definite` (design-sanctioned, but no code comment; a reader will read it as a use-after-move bug). (b) `provenance.cpp:940-1000`: `in[entry] = {}` + intersection means a descriptor first stored in a loop **body** and loaded in the header is always rejected — note it with the other conservative limits (`BLOCKER_DESIGN.md:431-466`). (c) `typed.cpp:1487-1499` accepts the tag `Iconst` from any block (no dominance requirement) — harmless (runtime guard), worth one comment.

---

## Scope

`git diff HEAD --name-only | grep -E '^(spec|docs|src/(frontend|parser|sema)|include/langc/(ast|lexer|parser|sema))'` → **none**. `src/driver/main.cpp:206-208`'s typed project-and-verify is explicitly authorized by `SCOPE.md:508-512`. Decisions remain within m04810/m06094/m06286 (`reports/m8/OWNER_DECISIONS_M8.md` untouched by source hunks). No scope violation.

## What I did not run

The 9-preset ctest/format/clang-tidy matrix — inspected as evidence only (`reports/m8/checks.tsv`, `test_counts.tsv`); I ran `build/debug/langc_ssa_ir_tests` (exit 0) and an isolated `g++` build of `tests/unit/ssa_ir_test.cpp` + `src/ssa/{typed,provenance,ssa}.cpp` + `src/support/error.cpp` for all mutations. No `/tmp` use: scratch trees lived under `$HOME` and were discarded.

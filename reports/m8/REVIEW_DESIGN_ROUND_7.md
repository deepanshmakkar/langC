I'll start by reading the key documents in parallel.MILESTONE: M8
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 1  MINOR: 1
FINDINGS: N4B-2, R53-2
EVIDENCE: `reports/m8/BLOCKER_DESIGN.md` (rev 4); `reports/m8/REVIEW_DESIGN_ROUND_6.md`; `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md:62,65,106,110,112,116,120,128,131,134,207,211,214,215`; `SCOPE.md:511-524`; `src/ssa/typed.cpp`; `src/driver/main.cpp:206-207`; `include/langc/ssa/typed_ir.h:208-217`

**N4B-2 — MAJOR — the §5.4 scan set "(a simple path)" is not the required set and is unsound**
`reports/m8/BLOCKER_DESIGN.md:269-274`; also `:338-341`. Spec anchor 03:62; `SCOPE.md:524`.
The operative clause ("does not re-enter `read_block` after leaving it") is correct, but the parenthetical "(a simple path)" changes the set under the standard graph reading (no repeated vertex), which is exactly the set the round-6 correction did **not** ask for (`canReachAvoiding(W,G,read_block)` / cut back-edges into `read_block`).
Counterexample (all proof-shape requires at `:245-251` and `:1716-1721` hold): `R: t=enum.tag(e); br H` → `H: cond_br p, B, G` → `B: enum.make(e,E,v1); br H` → `G: c=icmp eq t,v0; cond_br c,P,F` → `P: enum.payload(e,E,v0)`; E has non-unit `v0,v1`. R dominates G, read precedes compare, G strictly dominates P and is P's only predecessor. Runtime: read `v0` → H→B rewrites `v1` → H→G compares the stale pre-loop `t` (`v0`) → true → P. B is reachable from R and reaches G without re-entering R (`R→H→B`, `B→H→G`), so the cut-back-edges rule scans B and rejects; but B lies on **no** simple path `R→…→G` (every path through B repeats H), so a literal implementation never scans it, §5.4 sets the cell to `Definite{v0,E}` "regardless of the incoming state", and the payload on `v1` memory is accepted — unsound variant proof. Note the old formula quoted in round 6 (`dominates(read_block,W) && canReach(W,G)`) did scan B; only the rewording loses it. §6:340 also still says "per-guard walk of dominated blocks", which reintroduces the N-4b false reject.
Correction: delete "(a simple path)"; state the scanned set as `{read_block} ∪ {W : W reachable from a successor of read_block in CFG\{read_block} and W reaches G in CFG\{read_block}}` (two reachability runs, O(B+I) per guard); explicitly note cycles among non-read blocks are still scanned and only paths re-entering `read_block` are exempt; replace §6's "dominated blocks" with that set. Fixture must use `enum.make` (plain `store` of an aggregate pointee is rejected at `src/ssa/typed.cpp:1407-1416`).
Acceptance: the fixture above rejects; N-4b latch (`H→R` only) still accepts; post-compare write in G still rejects; §6 complexity sentence matches §5.4.

**R53-2 — MINOR — no §7 positive for the qualifier-only `ptr.offset.unsafe`**
`reports/m8/BLOCKER_DESIGN.md:377-384` vs `:42-47`. Anchor 03:131.
R53-1's acceptance check required `*mut u64 → *const u64` to verify, but §7 lists only the M8D-5 different-pointee negative (`:390-391`) and the null-pointee negative (`:391-392`). An implementation keeping `sameType(*inst.type, *operand_type(0))` (qualifier compare, `src/ssa/typed.cpp:232-234`) passes every §7 probe.
Correction: add the qualifier-only positive to §7 M1 positives. Acceptance: it verifies; reverting §1.5 to full-pointer `sameType` fails that test.

Verified fixed / no regression:
- N4B-1 core: N-4b accepts (H's every path to G re-enters R) and the pre-read `R` write is excluded; the index exception is sound because all block instructions execute on entry (`TerminatorKind::Trap` is a terminator, `include/langc/ssa/typed_ir.h:208-217`), so re-entry always re-executes `read`. Residual is N4B-2 only.
- R52-1 fixed: §8(a) (`:417-424`) matches §3 alias (`:120-132`) and §6 (`:330-334`); mixed symbolic/non-symbolic roots and count-0 documented; same-root known-disjoint and count-0 positives preserved; §7:380-384 consistent.
- R53-1 fixed: §1.5 requires both pointees non-null before `sameType`; §7:391-392 diagnostic/no-crash; every opcode whose layout/provenance touches a pointee already requires non-null in pass 1 (load/store/mem* `:1397-1435`, aggregate `:1453-1540`, enum `:1542-1550,1600-1606`, field/element/extract/insert `:1354-1373,1572-1598`), so pass 2 adds no new null deref.
- M8D-12, N-1..N-4, F1..F6, R5-1..R5-5 remain closed (sticky `known` `:102`; §5.2→§5.4 cross-ref `:234`; F1 ordering `:315-320`).
- Plan is source/semantics/spec-neutral: §1:56-58, §8:410; `fromSsa` (`src/ssa/typed.cpp:2378-2470`) emits only scalar opcodes (no `stack.addr`, aggregate, enum or mem*), so the new `allocation`/pointee requires cannot break the driver (`src/driver/main.cpp:206-207`). No owner decision needed (`SCOPE.md:522-524`, 03:62 token branch, M8D-14).

Skipped: no build/test execution, no fuzzing of the current verifier. Risk: an implementer may read "simple path" loosely and land on the intended semantics; the N4B-2 fixture should be encoded as a test so this cannot regress.
# M6 fixes — independent review round 3

Reviewed hash: `2587d86b9975f954b2a8cb0c011d391cb7eb82256067e4b214f15c2356015ed5`.
Verdict: NEEDS_CHANGES (2 critical / 3 major / 4 minor).

- R1 fixed: added region point sets and `RegionConstraint`; call results add argument-outlives
  constraints; `solveRegions` computes the transitive closure to a fixed point and rejects an
  unsatisfied subset with E0405. Signatures remain conservatively mapped.
- R2 fixed: Copy destination writes are checked from `dest_place` independently of `inst.dest`;
  shared-reference projected store E0404, mutable accepted.
- R3 fixed: accesses through a child carrier resolve to the child loan place before overlap checks;
  disjoint sibling field accesses are accepted; overlapping children still conflict.
- R4 fixed: added referent-storage-death, call-result fat carrier and region/outlives assertions.
- R5 fixed: tagged the synthetic borrow corpus as borrow-only and added a verifier→init→borrow
  pipeline fixture; ownership accepts projected stores through reference bases instead of E0403.
- R6 fixed: child loan parent range guard added.
- R7 fixed: removed dangling comment and marked `checkBorrowing`/`checkDrops` as M4 test
  compatibility boundaries.
- R8 fixed: loop test now carries the loan around the backedge into the header; forward worklist
  also processes newly reachable successors even when their initial state is unchanged.
- R9 fixed: driver re-runs `verifyInitialization` after drop elaboration before SSA.

Evidence: 54 borrow tests, 16/16 ctest, full 9-config gate 62 checks PASS.

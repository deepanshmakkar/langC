# M10b code review — fixes for round 10

Review under repair (`/tmp/acp-delegate/del_mwz2zq3f_gis3.out`): verdict `NEEDS_CHANGES`,
0 CRITICAL / 2 MAJOR / 2 MINOR. The reviewer rebuilt `578c1ae` plus the worktree in Release,
reproduced all 48/48 recorded workload hashes, ran the suite once per disabled pass and per
barrier mutant, and recounted the gate rows independently.

| # | Finding (round 10) | Fix | Evidence |
| --- | --- | --- | --- |
| R10-M1 MAJOR | the load-CSE memory-writer barrier had no test: deleting its `break` left the suite green, while `M10B_IMPLEMENTATION.md:77` claimed the barrier was covered | new fixture `testLoadCseRespectsCall` (`alloca; load; call touch; load; add`): the first load has no preceding store, so store forwarding cannot remove it first, and deleting the barrier merges the two loads → `assert(countKind(…, Load) == 2)` fails. Placing it after the call also exposed a redundant disjunct: `aliasOf` already answers `MayAlias` for any non-access instruction, so `memoryWriter(prior) && aliasOf(prior, load) != Alias::NoAlias` covers calls and effect-bearing writers in one condition (the duplicate `prior.kind == Call ||` was removed here and in `storeForward`) | `testLoadCseRespectsCall`; mutants `load-cse-call-barrier` and `store-forward-barrier` (both killed, rc 134); `reports/m10b/mutations.log` |
| R10-M2 MAJOR | both `load-licm` barriers were unpinned: deleting the call sentinel (`written.push_back(kNoValue)`) or the store arm left the suite green, because the only load-licm fixture has neither a store nor a call in the loop | two loop fixtures on the canonical shape: `testLoadLicmRespectsStore` (a store to the same slot inside the loop) and `testLoadLicmRespectsCall` (`call touch` inside the loop); both keep two stores outside the loop so promotion declines first, assert exactly one load survives and that no load sits in a block that jumps into the header | `testLoadLicmRespectsStore`, `testLoadLicmRespectsCall`; mutants `load-licm-store-barrier`, `load-licm-call-sentinel` (both killed, rc 134) |
| R10-m1 MINOR | DSE's "intervening aliasing load" branch cannot fire at O2 — `store-forward` runs first and removes every load that reads the exact access, and V8 admits no other overlapping access to one slot — yet `PROPOSAL.md:244` promised one mutant per guard | the dead branch is deleted (code and promise now agree) and the remaining writer barrier keeps one condition; the reasoning and the review ID are recorded in the comment, `RESEARCH_RECORD.md` §5 and `TRACEABILITY.md`. DSE's remaining barrier gained a real pin: `testDeadStoreRespectsCall` (a call between two identical stores keeps both) and mutant `dse-call-barrier` | `testDeadStoreRespectsCall`; `dse-call-barrier` killed (rc 134); `PROPOSAL.md` §6 mutation bullet |
| R10-m2 MINOR | `PROPOSAL.md:252-255` overstated the randomized test: with one pass disabled only `slot-promote` and `load-licm` change its verdict, `sroa`/`store-forward`/`load-cse`/`dse` do not | the evidence bullet now names the detection limit and points the four remaining passes at their fixtures and `disable_pass` mutants; the test comment and `M10B_IMPLEMENTATION.md` §5 say the same | `tests/unit/ssa_opt_test.cpp` `testRandomizedMemoryInvariants` comment; `PROPOSAL.md` §6; `M10B_IMPLEMENTATION.md` §5; `TRACEABILITY.md` gap 9 |

Mutation inventory: 39 → 44 mutants (`load-cse-call-barrier`, `store-forward-barrier`,
`dse-call-barrier`, `load-licm-call-sentinel`, `load-licm-store-barrier`), all killed;
`reports/m10b/mutation-labels.txt` and the `mutation-count` gate row agree both ways.

Not changed: no transformation semantics (the deleted DSE branch was unreachable; the two merged
barrier conditions are equivalent because `aliasOf` returns `MayAlias` for non-accesses), no
verification rules, no contract texts, no pipeline order or stage count (O2 stays 24), no spec or
`SCOPE.md` edits, no M10a commit movement. Emitted IR is unchanged, so the 48/48 byte equality and
the `reports/m10/m10a_extra.tsv` baseline refresh stay valid.

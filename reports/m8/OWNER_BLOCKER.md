# M8 OWNER_BLOCKER

Date: 2026-11-18
Reviewer run: `del_mwlppfvx_98uo`
Reviewed staged hash: `1eb1f584c04c6da2e492fa9fa65110442f7f5c7958669e68d1e493433d79a95f`
Base: `36e4df34f662`

Verdict: **OWNER_BLOCKER** (8 critical, 7 major, 4 minor). Full findings:
`reports/m8/REVIEW_ROUND_1.md`.

Decisive finding M8-B1: `SCOPE.md` §12 states “This amendment does not authorize M8 or
any later milestone”; `PROJECT_LEDGER.md` still says “No M8 started.” The typed-SSA engine
is not wired into `src/driver/main.cpp`; the source frontend remains scalar. Therefore the
M8 gate cannot be reviewed as authorized work.

Owner input required (choose one):

1. Approve a written M8 scope amendment authorizing the typed-SSA engine boundary **and**
   state explicitly whether source-pipeline integration is required in M8. If integration
   is required, M8 remains blocked until `typed_ssa` is wired into the driver and a source
   fixture produces/verifies typed SSA.
2. Defer M8 and direct removal/withdrawal of the staged M8 work from the milestone gate.

No M8 commit was made. The staged work and evidence remain in the working tree.

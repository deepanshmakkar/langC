# M6 review round 1 fixes

Review: `reports/m6/REVIEW_ROUND_1.md` (NEEDS_CHANGES, 5 critical / 9 major / 4 minor).

- C1 shared/shared: extra conflict loop restricted to mutable loans or mutable access; non-vacuous test.
- C2 mutable child access: carrier loans plus ancestor chain allowed for accesses through a deref.
- C3 call results: dest inherits reference-argument loan sets; no-argument calls get a local loan.
- C4 write through shared/deref place: projected destination is checked; carrier is a use.
- C5 M6 boundary: `checkDrops` accepts M6 opcodes; initialization runs before borrow.
- M1 BoundsCheck base/index/length/proof ranges validated in MIR verification and ownership.
- M2 reborrow requires a deref projection and a live carrier.
- M3 conservative call-result outlives mapping; escaping results E0405.
- M4 child loan place composes parent place with reborrow projections.
- M5 initialization before borrow/NLL in driver.
- M6 mutable-reference `Copy` is E0406.
- M7 exclusive reference arguments are consumed; later use is E0402.
- M8 added live-carrier, child-access, call-inheritance, consumption and exact-count tests.
- M9 logical fat pair retained per language spec; physical layout deferred to M8.
- m1 one diagnostic per instruction span/file.
- m2 MIR verifier validates borrow source/destination/flags.
- m4 second-live-reborrow test moves instead of copying.

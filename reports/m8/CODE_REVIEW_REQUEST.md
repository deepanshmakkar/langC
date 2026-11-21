# M8 code review request (round 23)

- Milestone/gate: M8, typed SSA provenance and enum verification.
- Base commit: `36e4df34f662` (M8 is the uncommitted change set).
- Frozen diff: `reports/m8/M8.diff`; sha256 in `reports/m8/M8.diff.sha256`. Generate with `git diff HEAD -- . ':(exclude)reports/m8/M8.diff' ':(exclude)reports/m8/M8.diff.sha256'`. The diff is intentionally git-ignored (`.git/info/exclude:28`); verify the recorded hash instead of expecting an empty worktree diff.
- Design (PASS): `reports/m8/BLOCKER_DESIGN.md` (see §8 limits).
- Prior code reviews: `reports/m8/REVIEW_CODE_ROUND_1.md` ... `REVIEW_CODE_ROUND_16.md` (round 16 findings).
- Round-16 extent model and round-17/18 fixes: `reports/m8/FIXES_CODE_ROUND_16.md`,
  `reports/m8/FIXES_CODE_ROUND_17.md`, `reports/m8/FIXES_CODE_ROUND_18.md`, `reports/m8/FIXES_CODE_ROUND_19.md`, `reports/m8/FIXES_CODE_ROUND_20.md`, `reports/m8/FIXES_CODE_ROUND_21.md`, `reports/m8/FIXES_CODE_ROUND_22.md`, `reports/m8/FIXES_CODE_ROUND_23.md`,
  `reports/m8/OWNER_DECISION_EXTENTS.md`.
- Owner decision (resolved): `reports/m8/OWNER_DECISION_EXTENTS.md` (hybrid extent/provenance model, option 3).
- Spec: `spec/compiler_toolchain_spec_v2_1/03_IR_AND_OPTIMIZATION_SPEC.md` lines 54,62,65,71,104,105,106,110,112,116,120,124,128,129,130,131,134,141,207,211,214,215; `SCOPE.md` 511-524.
- Evidence: `reports/m8/checks.tsv` (78 PASS, 0 FAIL) and `reports/m8/logs/<check>.log` (git-ignored, on disk), both produced by `reports/m8/run_checks.sh`; `reports/m8/test_counts.tsv` (9 configurations, 19/19 each).
- Implementation summary: `reports/m8/M8_IMPLEMENTATION.md`.
- Review the frozen diff, code, tests, spec and evidence independently. Do not edit or write repository files. Return exactly one verdict PASS / NEEDS_CHANGES / OWNER_BLOCKER.

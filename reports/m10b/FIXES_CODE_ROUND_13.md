# M10b code review round 13 — fixes

Reviewer run `del_mwzuaigt_ex0h`, fresh context, `opencode-go/deepseek-v4.1-flash`, thinking `max`:

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 2
FINDINGS: M10b-R13-m1 (reports/m10b/M10B_IMPLEMENTATION.md:36-37,41-43,56-57);
          M10b-R13-m2 (reports/m10b/RESEARCH_RECORD.md:123-124)
```

It confirmed the frozen diff hash `375b7bb9…`, `cmp` against the gate's exclusion list rc 0, HEAD
`578c1ae`, no `spec/`/`SCOPE.md` changes, no M11, no `git diff --check` errors, 102/102 gate rows
with one log each, 9 configurations × 21 ctest tests, 48/48 byte equality, 46/46 mutants, O1 9 /
O2 24 stages, and it independently rebuilt the debug suite (rc 0). Round-12 items F2, F3, F4, F5,
F6, F7 passed, including a probe proving the uncalled-function duplicate fixture now pins the
program-wide scan (fails at `ssa_opt_test.cpp:2485` with the check removed, rc 134; rc 0 restored).

| # | Severity | Finding | Fix |
| --- | --- | --- | --- |
| m1 | MINOR | §2 still cited diagnostics that do not exist (`SSA value used before definition`, `SSA aggregate access is not a field`), and V6 repeated V11's exact-field rule | V3 now lists the three real `require_defined` messages (`SSA use of undefined value`, `SSA value used outside its dominator`, `SSA use before definition in block`); V6 is width/offset only (`SSA scalar access must cover the whole slot`); V11 keeps the exact-field restriction with the real `SSA aggregate access is not an exact field` |
| m2 | MINOR | `RESEARCH_RECORD.md` DSE section still said "V8 admits no other overlapping access" | Now V5/V6/V11, with the O2 order (`load-cse` in between) and the round-11 precondition caveat recorded |

Every backticked `SSA …` diagnostic in `M10B_IMPLEMENTATION.md` §2 was checked to exist literally in
`src/ssa/ssa.cpp` (templates `<fn>`, `<callee>`, `…` excepted); all 19 match.

## Evidence after the fixes

- `reports/m10b/M10B.diff` regenerated; hash in `reports/m10b/M10B.diff.sha256`.
- Full gate `bash reports/m10b/run_checks.sh` rc 0, 102/102 PASS (`reports/m10b/checks.tsv`).
- HOUSEKEEPING (reviewer note): `reports/m10b/logs/build_round11.log` and `logs/build_round12.log`
  are stray build logs, untracked, excluded and outside the frozen diff; removed.

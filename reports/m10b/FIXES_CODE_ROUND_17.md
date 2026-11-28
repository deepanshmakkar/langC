# M10b code review round 17 — fixes

Reviewer run `del_mwzzowso_og5g`, fresh context, `opencode-go/deepseek-v4.1-flash`, thinking `max`:

```text
MILESTONE: M10b
VERDICT: NEEDS_CHANGES
CRITICAL: 0  MAJOR: 0  MINOR: 1
FINDINGS: M10b-R17-F1 reports/m10b/M10B_IMPLEMENTATION.md:105 (secondary: FIXES_CODE_ROUND_16.md:23)
```

Round-16 F1 and F2 passed on independent inspection: the reviewer confirmed the `alias-default` anchor
is unique and inside `aliasOf`, flips the real trailing `return Alias::MayAlias;`, and kills
`testAliasModel` at `tests/unit/ssa_opt_test.cpp:2808` on the partial-overlap pair when applied by
hand; 47/47/47 labels across script, list and log; the alias rule and contract string now enumerate
all cases and match `PROPOSAL.md` §5.1. It reproduced the frozen diff hash `ac63064c…`, HEAD
`578c1ae`, no `spec/`/`SCOPE.md` edits, 102/102 gate rows with matching logs, the 9/24 stage dumps,
the memory differential at O0/O1/O2 (stdout `9`), an independent 48/48 byte-equality rebuild against
`git archive 578c1ae`, plus scratch GCC Debug and Clang ASan builds (21/21 each). No code defect.

| # | Severity | Finding | Fix |
| --- | --- | --- | --- |
| F1 | MINOR | The mutant breakdown in `M10B_IMPLEMENTATION.md:105` listed the inline slot-refusal mutant as a separate category although it is one of the twenty-four `run_mutant` directives, so the enumeration summed to 48 while the total is 47 | The inline clause was folded into the `run_mutant` examples; the categories now sum to 47 (6 `disable_pass` + 17 `disable_check` + 24 `run_mutant`), and the round-16 note that described the old wording was updated to say so |

## Evidence after the fixes

- `grep -c '^disable_pass '` = 6, `grep -c '^disable_check '` = 17, `grep -c '^run_mutant '` = 24 in
  `reports/m10b/mutations.sh`; `reports/m10b/mutations.log` has 47 kills, 0 survived.
- `reports/m10b/M10B.diff` regenerated; hash in `reports/m10b/M10B.diff.sha256`.
- Full gate `bash reports/m10b/run_checks.sh` rc 0, 102/102 PASS (`reports/m10b/checks.tsv`).

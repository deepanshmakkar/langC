# M12 Final Report

## Verdict

Independent acceptance review: **PASS**, 0 critical / 0 major / 0 minor, findings NONE.

```text
MILESTONE: M12
VERDICT: PASS
CRITICAL: 0  MAJOR: 0  MINOR: 0
FINDINGS: NONE
EVIDENCE: reports/m12/reviewer-final.diff sha256 11853c41202990f20e1090fb24a7597ae2140b4564d22c0bd7a1e54c469dbb15; reports/m12/reviewer-final.status sha256 07fbb526505cce1a12d4604514fd7d9c0b6661668f324eab4300c9537519c4b9; reports/m12/reviewer-final-full-regression.log sha256 26ee4aa74ab12d2bd3b80357f05d43d832af899b777859288ea7152ab99a1871 (Debug 27/27); reports/m12/reviewer-round3-{release,ubsan,asan-ubsan,gcc}-regression.log (27/27 each); reports/m12/reviewer-round2-fix.log (4/4); reviewed tree sha256 (diff) 11853c41202990f20e1090fb24a7597ae2140b4564d22c0bd7a1e54c469dbb15.
```

Reviewer run: `del_mx1w9b0i_zbb2`, authorized by owner `m07945` under D11 for M12 only, `opencode-go/beam-free`, `xhigh`, fresh read-only independent context. Full saved result: `reports/m12/reviewer-final.txt`.

## Accepted commit

Implementation commit: `4a493e85bb2bbb51144bdbf9b2975abdf4a6c11c`.

The exact reviewed tree was cut from base `84dbee0c96232e649c6553a45c551357d9fe568d`, with `git diff HEAD` SHA256 `11853c41202990f20e1090fb24a7597ae2140b4564d22c0bd7a1e54c469dbb15` and `git status --porcelain` SHA256 `07fbb526505cce1a12d4604514fd7d9c0b6661668f324eab4300c9537519c4b9`. Byte-for-byte comparison after the verdict confirmed the working tree still matched both artifacts. Only acceptance documentation and post-commit evidence were added afterward.

## Scope

M12 delivers the remaining in-scope native backend/runtime work: scalar and SSE2/float lowering, direct/private/C calls, GP and XMM argument banks, stack arguments, aggregate and sret ABI, fat-descriptor pointer ABI, and the exact C runtime ABI with allocation, output, file and panic ownership tests.

Owner `m07085`, reaffirmed by `m07911`, explicitly deferred floating-point source support, non-i32 integer-width source support, `extern "C"`, `unsafe`, bundled modules and their canonical language-side fixtures. These are recorded in `SCOPE.md` §12, `research/DECISION_LOG.md` D12 and `PROJECT_LEDGER.md` D12. They are future work with no milestone assignment and are not claimed as M12 acceptance. No remaining in-scope criterion was waived.

## Evidence

| Check | Result | Artifact |
|---|---|---|
| Frozen reviewed diff | SHA256 `11853c41202990f20e1090fb24a7597ae2140b4564d22c0bd7a1e54c469dbb15` | `reports/m12/reviewer-final.diff` |
| Frozen reviewed status | SHA256 `07fbb526505cce1a12d4604514fd7d9c0b6661668f324eab4300c9537519c4b9` | `reports/m12/reviewer-final.status` |
| Debug pre-review full regression | 27/27, 68.01 s, exit 0 | `reports/m12/reviewer-final-full-regression.log` |
| Debug post-review full regression | 27/27, 66.93 s, exit 0, SHA256 `b9bab3004188628a999cf8324a6442dae5e09a07309bb313d8f1574cdb0dcfb1` | `reports/m12/postreview-full-regression.log` |
| Release / UBSan / ASan+UBSan / GCC | 27/27 each | `reports/m12/reviewer-round3-release-regression.log`, `reports/m12/reviewer-round3-ubsan-regression.log`, `reports/m12/reviewer-round3-asan-ubsan-regression.log`, `reports/m12/reviewer-round3-gcc-regression.log` |
| Targeted machine/runtime/ABI checks | 4/4 | `reports/m12/reviewer-round2-fix.log` |
| Post-commit Debug reconfigure/build/CTest | 27/27, 76.17 s, exit 0 | `reports/m12/postcommit/configure.log`, `build.log`, `ctest.log` |
| Diff hygiene | clean | `git diff --check` |

Review rounds are retained: `reports/m12/reviewer-round1.txt`, `reports/m12/reviewer-round2.txt`, `reports/m12/reviewer-final.txt`. The two exploratory Beam rounds returned actionable `NEEDS_CHANGES`; both findings were fixed and pinned by regressions before the PASS round. Three configured deepseek reviewer contexts failed before tool use; the failure record and its owner resolution are in `reports/m12/OWNER_BLOCKER.md`.

## Residual limits recorded, not waived

Source-level features deferred by D12 are not implemented or claimed. This milestone does not authorize later milestones. The reviewer route authorization from `m07945` is M12-only.

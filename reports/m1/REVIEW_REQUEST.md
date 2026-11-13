# M1 Independent Review Request — Round 2

**Milestone:** M1 — Build and repository foundation
**Gate:** `SCOPE.md` §8 M1
**Base commit:** `d8e98929366f` (`chore: import approved scaffold baseline`)
**Diff:** `reports/m1/M1.diff` (working tree against base; includes untracked new files)
**Previous review:** `reports/m1/REVIEW_ROUND_1.md` — `NEEDS_CHANGES`, 5 minor.
**Fix record:** `reports/m1/FIXES_ROUND_1.md`.
**Evidence:** `reports/m1/environment.txt`, `reports/m1/checks.tsv`,
`reports/m1/test_counts.tsv`, `reports/m1/logs/`, and
`reports/setup/ORCHESTRATION_AND_SANDBOX_VERIFICATION.md`.

## Required M1 scope

- CMake/Ninja C++20 compiler foundation.
- C++20 runtime build target.
- CI/build configuration.
- `clang-format`, `clang-tidy`, compiler warnings and static analysis.
- Separate Debug, Release, ASan and UBSan configurations.
- Stable typed IDs.
- Typed `Error`/`Result` infrastructure distinguishing source errors from internal errors.
- Unit-test harness.
- Deterministic `langc version` with compiler version, git/build ID, target triple and
  LLVM version or an explicit unavailable marker.

`SCOPE.md` and the normative `spec/compiler_toolchain_spec_v2_1/` are authoritative.
Reject any unsupported scope creep or weakened acceptance criterion.

## What to inspect independently

- The exact diff, not only this summary.
- `CMakeLists.txt`, `CMakePresets.json`, runtime target, headers, driver, tests and CI.
- Whether every gate is evidenced by saved commands and results.
- Whether sanitizer builds are genuinely instrumented and tests actually execute.
- Whether `langc version` is deterministic and contains all required fields.
- Whether typed IDs are stable/distinct and `Error`/`Result` preserves source vs internal
  error categories.
- Whether formatting and static analysis cover the source tree.
- Whether the ledger/setup records match the evidence.

## Notes for the reviewer

- The owner reported orchestration/sandbox verification complete; the local read-only
  bubblewrap probe is recorded in `reports/setup/`.
- The root `SCOPE.md` status line said `PENDING OWNER APPROVAL`; the owner approval was
  already recorded in `PROJECT_LEDGER.md` D04 (2026-11-13), so the stale status line was
  corrected to `APPROVED` without changing scope or semantics. Review this as a
  documentation consistency fix.
- GitHub-hosted CI was not available in this session. The workflow YAML parses and the
  equivalent local matrix/quality checks pass; this limitation is stated in the ledger.
- The version build ID in the current evidence is `d8e98929366f-dirty` because M1 is not
  yet committed. The contract compares it to `git rev-parse --short=12 HEAD` and allows
  the `-dirty` suffix. After `PASS`, the same source is committed, a clean build is made,
  and the version evidence is regenerated against the M1 commit without `-dirty`.
- The baseline scaffold was imported from files owned by an unmapped UID; writable
  directories were recreated by the implementer. Old `*.__old` directories remain at
  repository root but are ignored by `.gitignore` and are not part of the diff.
- `docs/MVP_SCOPE.md` is retained historical material and is explicitly marked
  superseded by root `SCOPE.md`.
- Round 2 must verify that F1–F5 are closed, not merely described as fixed.

## Review constraints

- Read-only: do not edit or write to the repository.
- Independent: do not trust implementer claims; run or inspect checks yourself.
- Return exactly one verdict in the `AGENTS.md` format: `PASS`, `NEEDS_CHANGES` or
  `OWNER_BLOCKER`.
- `NEEDS_CHANGES` findings must give severity, file:line, spec reference, evidence,
  correction and acceptance check.
- Ordinary defects are not owner blockers.

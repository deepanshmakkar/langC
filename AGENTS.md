# Agent Rules

## Authority
- `spec/compiler_toolchain_spec_v2_1/` is normative and read-only.
- Root `SCOPE.md` is the approved MVP boundary. Exclusions are deferred, not removed from v2.1.
- `AGENTS.md` defines workflow; `PROJECT_LEDGER.md` records state/decisions; `reports/` stores evidence.
- Stop and record `OWNER_BLOCKER` for scope/semantic changes, spec conflicts or owner-only decisions. Never guess.

## Model Roles
- **Implementer:** primary OpenCode session; `opencode-go/deepseek-v4.1-flash`, variant `high`; full repository write/terminal access.
- **Reviewer:** fresh OpenCode `reviewer` subagent; `opencode-go/deepseek-v4.1-flash`, variant `max`; independently inspect the exact diff, relevant specification and test evidence.
- Configure model and variant in the respective `.opencode/agents/*.md` files or OpenCode configuration. Do not configure models through this file.
- One writer only: the implementer. Reviewer must not edit or write to the repository.
- **Isolation caveat:** denying the reviewer OpenCode's edit permission does not prevent shell-based writes. Require an OS-enforced read-only repository boundary. Never claim hard isolation without verifying it.
- Reviewer cannot alter scope, waive failed checks or override the normative specification.

## Required Milestone Loop
1. Read the active gate in root `SCOPE.md` and only the relevant v2.1 sections.
2. Implement; run all required build, positive, negative, regression and quality checks. Save commands, exit codes, counts and logs under `reports/<milestone>/`.
3. Review the exact current diff. Launch the `reviewer` subagent through OpenCode's `subagent` tool in a new context every round. Provide milestone/gate, specification paths, diff/base commit and evidence paths. Require independent inspection; do not ask the reviewer to trust implementer claims.
4. Wait for the subagent's complete result. A dispatch notification is not a verdict. Save the full review result under `reports/<milestone>/`. The reviewer must not write into the repository.
5. Reviewer returns exactly one verdict:
   - `PASS` — all gates evidenced; no unresolved in-scope findings.
   - `NEEDS_CHANGES` — actionable defect/evidence gap; each finding gives severity, file:line, spec reference, evidence, correction and acceptance check.
   - `OWNER_BLOCKER` — genuine owner decision, scope/semantic change, spec conflict, or unavailable/invalid build/review capability. Ordinary defects are not owner blockers.
6. On `NEEDS_CHANGES`, fix every actionable in-scope finding, rerun affected checks/regressions, then launch a **fresh reviewer context** against the new diff. Repeat automatically, with no owner prompt and no fixed cycle limit. Resolve disputed findings with evidence; never silently waive them.
7. After `PASS`, confirm the working tree still matches the reviewed diff and all gates pass. Update ledger, commit, then continue to the next authorized milestone. Never self-approve or claim an unrun check passed.

## Reviewer Output
Keep the verdict compact; put reasoning in the saved review result:

```text
MILESTONE: M<n>
VERDICT: PASS | NEEDS_CHANGES | OWNER_BLOCKER
CRITICAL: <n>  MAJOR: <n>  MINOR: <n>
FINDINGS: <IDs + file:line, or NONE>
EVIDENCE: <report paths>
```

## State, Output and Cache
- Ledger: current milestone, decisions, blockers/resolutions, accepted commits. Append event history; keep it compact.
- Reports: full logs, diffs, review findings and test evidence.
- User-visible output: one status line. On `OWNER_BLOCKER`, one short alert with the exact owner input needed. No narration.
- Keep stable prompts/model settings unchanged during a milestone. Read only active scope/relevant spec; pass paths rather than copying large files/logs. Redirect routine command output to reports.
- Minimize repeated context and output, never correctness reasoning or required verification.

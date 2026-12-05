# Project Instructions

## Core rule
Implement only the currently approved milestone. The project owner controls scope and acceptance.

## Engineering
- Prefer the smallest correct implementation.
- Follow YAGNI. No speculative features, abstractions, frameworks or dependencies.
- Avoid unnecessary files, layers, comments and documentation.
- Do not refactor unrelated code.
- Preserve existing design unless a change is necessary.
- Optimize only when justified by evidence.

## Workflow
1. Read the applicable project specification and milestone.
2. Identify ambiguities before implementation.
3. Implement only approved requirements.
4. Build and run relevant tests.
5. Inspect the final diff.
6. Obtain an independent review using the `reviewer` delegation role.
7. Fix confirmed defects and request re-review.

## Verification
- Never claim a test passed unless it was executed.
- Report exact commands and actual results.
- Distinguish defects from optional improvements.
- Do not hide failed tests or incomplete checks.

## Milestone control
- The reviewer must use fresh context and independently inspect source and test evidence.
- Reviewer findings must not be silently discarded.
- Only the project owner can accept a milestone.
- Never start another milestone without explicit approval.

## Communication
- Be extremely concise.
- No progress narration or unnecessary explanations.
- Report only decisions, changed files, test results, blockers and required approvals.
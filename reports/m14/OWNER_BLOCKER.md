# M14 owner blocker B04

- Date: 2026-11-30.
- Trigger: user message m12821, "move to m14 now".
- Status: OPEN.
- Base: `9c6ca12c11122261f3cd34b8d866dc5d7bef4618`; M13 accepted, tree otherwise clean except untracked `.opencode/`.

## Why this is an owner blocker

Current authority explicitly stops at M13:

- `SCOPE.md:124` and `SCOPE.md:510`: the M13 source amendment "does not change the normative specification or authorize M14+"; "no M14+ capability is authorized".
- `PROJECT_LEDGER.md` D13: approved by owner `m08061`, "no M14+ authorization".
- `PROJECT_LEDGER.md` D11: the alternative `opencode-go/beam-free` reviewer route is approved for M11/M12/M13 only, with "no authorization for later milestones".
- The configured D09 reviewer (`deepseek/deepseek-flash` / `max`) previously produced no usable verdict (HTTP 402 / thinking-only no-op), so the reviewer route for M14 is an owner-only decision, not an implementer choice.

M14 is listed in `SCOPE.md:430` and its normative gate is in `spec/compiler_toolchain_spec_v2_1/08_EXECUTION_PLAN_AND_QUALITY_GATES.md:100-104`, but that navigation/gate text is not itself a current authorization to implement it.

## Exact owner input needed

1. Explicitly authorize M14 implementation and amend `SCOPE.md` §12 and the ledger to replace "no M14+ capability is authorized" with the exact M14 boundary.
2. Specify the M14 reviewer route: extend D11 (`opencode-go/beam-free`, strongest supported reasoning, fresh/read-only/independent) to M14, or name another usable route.
3. Confirm whether M14 keeps the M13 source subset frozen (`SCOPE.md` §3) or grants any new source-level capability; the default for this blocker is frozen source scope, M14 backend-only.

No source code has been changed for M14. No M14 gate is claimed.

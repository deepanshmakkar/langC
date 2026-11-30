# M14 owner blocker B04

- Date: 2026-11-30.
- Trigger: user message m12821, "move to m14 now".
- Status: RESOLVED 2026-11-30 by owner message `m12851`; B04 closed. M14 authorization is recorded in `SCOPE.md` §12, `research/DECISION_LOG.md` D14 and `PROJECT_LEDGER.md`.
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

## Resolution (owner `m12851`)

The owner explicitly authorized M14, extended D11's `opencode-go/beam-free` reviewer route to M14 only at strongest supported reasoning, froze the M13 source subset, and required dependency inspection/planning before implementation. The exact authorization is recorded in D14. No M14 compiler implementation has started; only planning is authorized at this point.

The owner message states M13 review remains pending and names DeepSeek `max` as the M13 reviewer. Repository evidence shows M13 independent PASS under D13's Beam route (`reports/m13/reviewer-round2.txt`, `reports/m13/reviewer-round3.txt`) and accepted commits `f58bd8c`, `6882a6d`, `9c6ca12`. This discrepancy is preserved in D14; no M13 acceptance criterion or verdict was changed, and the condition that M13 PASS before M14 implementation is satisfied by the existing record. No M12/M13 reopening occurred.

The implementer session currently reports `PI_PROVIDER=opencode-go`, `PI_MODEL=hy4-flash-free`. The owner requested HungerG Free; this environment/model identifier is recorded for transparency. No model change was made by this session; implementation planning proceeds in the primary implementer session, and any model mismatch must be resolved by the owner before delegating M14 write work outside the one-writer workflow.

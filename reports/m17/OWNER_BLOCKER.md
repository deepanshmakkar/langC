# M17 closure — OWNER_BLOCKER

Date: 2026-12-02. Scope/authority conflict, not an ordinary defect.

## State
- Last accepted milestone in `PROJECT_LEDGER.md` is M14 (`392368e`). M15 acceptance is recorded only by commit `e4134f0`; M16 has `reports/m16/` plans but no review/gate evidence; `reports/m17/` had only `post_m16_diffstat.txt`.
- HEAD `80a3a65` contains three unaccepted feature groups:
  - `6baefef` M17 `while` loops + control-flow lowering (roadmapped: `reports/post-m16/ROADMAP.md:7`).
  - `505a592` "feat(m18): mutable bindings and assignment expressions" + `548bb7e`, `d83f844` (C-style `for`), `1e45f49`, `767c4a1`, `7315b21` (loop-carried mutability, frontend/sema/MIR/SSA work).
  - `80a3a65` logical operators (`&&`, `||`) in parser, sema, MIR short-circuit lowering, evaluator, typed SSA, optimizer.

## Conflicts
1. `reports/post-m16/ROADMAP.md:8` defines M18 as structs/enums. `505a592` labels mutable bindings as M18, so the tree's milestone numbering does not match the owner-approved roadmap.
2. `spec/compiler_toolchain_spec_v2_1/01_LANGUAGE_SPEC.md:209,530` excludes `for`; D17 (`SCOPE.md:571`) authorized only `while`-style source-level loops.
3. `SCOPE.md:218` lists logical operators `&&`, `||` as explicit MVP exclusions; no decision-log entry authorizes them. They were added in `80a3a65` and now break two accepted M2 gates: `langc_check_contract` and `langc_m2_golden` both fail on `true && false` being accepted (`reports/m17/ctest-debug.log`).
4. Reviewer route conflict: `AGENTS.md:10-12` names `opencode-go/deepseek-v4.1-flash` (`max`); `research/DECISION_LOG.md:170` (D17) names `deepseek/deepseek-flash` (max).

## Owner input required (pick one)
- **A — strict:** M17 is `while` only; revert/quarantine `for`, mutable binding/assignment and logical operators; restore M2 gates.
- **B — amend (recommended):** record a scope amendment in `SCOPE.md` + `research/DECISION_LOG.md` that authorizes, as M17 closure, source-level loops (`while` and C-style `for`), mutable bindings/assignment with loop-carried mutability, and logical operators `&&`/`||`; then update the M2 negative fixtures that assert those are unsupported, and close M17 with six-config gates, fresh independent review, ledger row and commit. Structs/enums stay as the next milestone.
- **C — B plus renumber:** also renumber the roadmap so mutable bindings/assignment become their own milestone and structs/enums move to M19.

Also confirm the reviewer route to use for the fresh independent review (`opencode-go/deepseek-v4.1-flash#max` or `deepseek/deepseek-flash`).

## Evidence collected so far
- `reports/m17/configure-debug.log`, `reports/m17/build-debug.log` (exit 0), `reports/m17/ctest-debug.log`: 33/35 pass, 2 failures both from the M2 logical-operator negatives.

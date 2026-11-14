# Bridge review round 13 request

Review base: `c8139176bfb88499c3d2e8742c15da72473bcb4c` plus the owner-approved limited bridge scope (`SCOPE_AMENDMENT_PROPOSAL.md`).
Exact diff: `reports/bridge/Bridge.diff` (contains staged working tree; excludes itself).
Gate: `reports/bridge/run_checks.sh` 61 checks, 9 configurations × 15/15, bridge contract 105, debug CTest 15/15.

Round-9 finding corrections (all prior corrections retained):
- F9-1 the unselected const `if` branch is structurally checked for names and arm type without evaluating values (`E0301`/`E0201`/`E0305`);
- F10-1 legal signed-minimum spellings in an unselected branch are typed as `i32` without evaluation; positive `2147483648` remains `E0305`;
- F11-1 deep unselected branches emit one `E0703` instead of being silently accepted; F11-2 `run_checks.out` regenerated.
- F12-1 README bridge description now matches the actual cast/CTFE surface.
- F9-2 a known function used as a constant emits `E0305` mentioning the function, not `E0201`;
- F9-3 loader failure paths erase the `visiting` key, so a failed module reload cannot fabricate a cycle `E0204`.

Verdict format: PASS / NEEDS_CHANGES / OWNER_BLOCKER. Do not modify repository files.

Round-3 verification:
- M1 module const rewriting/import/cycle; M2 root crate imports; M3 CTFE one-limit diagnostics; M4 cumulative budget; M5 diff/hash identity; M6 regression coverage; m1–m4 minor cases.

Round-4 corrections: same-module calls/args; private const initializer E0203; const/import collision; final diff/hash identity; const type poison; one E0703 on long chains; 40-check regression suite.

Round-5 corrections: lexical local scoping; root cycle identity; private const initializer span; 61-check gate accounting; cached diff check; 46-check contract.

Round-6 corrections: diamond module reuse; implicit-root cycle/declared-root crate behavior; initializer shadow scope; declared-root main target; 54-check contract.

Round-7 corrections: minimum remainder trap; legal minimum literal spellings; module const diagnostic file/span; 66-check contract.

Round-8 corrections: CTFE negation upper overflow bound; minimum-literal regression false-pass; 76-check contract.

Round-9 corrections: const `if` untaken-branch analysis; function-item `E0305`; loader `visiting` leak; 89-check contract.

Round-10 correction: unselected-branch signed-minimum literals; 99-check contract.

Round-11 corrections: no silent structural depth cap; refreshed gate output; 105-check contract.

Round-12 correction: README bridge scope wording.

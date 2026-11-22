# M9 round-1 review fixes

Verdict under repair: `reports/m9/REVIEW_CODE_ROUND_1.md` (NEEDS_CHANGES, 3 CRITICAL, 1 MAJOR, 3 MINOR).

| finding | fix | evidence |
|---|---|---|
| F1 CRITICAL SCCP did not terminate and could fold `phi[parameter, const]` | lattice now starts every parameter and undefined value at `Overdefined`, and every merge is the monotone join (`Unknown` bottom, differing constants → `Overdefined`); no value is demoted | `../ssa/opt.cpp` `sccp`; unit `testParamPhiIsNotFolded`; probe `pick(a)` terminates at O1 |
| F2 CRITICAL DCE deleted may-trap instructions with dead results | `mayTrap()` predicate plus DCE roots for `Neg`, `Add`/`Subtract`/`Multiply`, `Divide`, `Remainder`, calls; `neg(neg x)` combine removed because it hid the inner trap | unit `testDeadTrapsSurvive`; probes `dead_trap`, `dead_overflow`, `double_neg` keep status 132 at O0 and O1; workloads added |
| F3 CRITICAL DCE removed phi incoming definitions | every phi incoming value is marked live (conservative; edges are not removed by DCE) | unit `testDeadPhiKeepsIncoming`; probe with a dead phi whose incoming values are instructions now builds at O1 |
| F4 MAJOR evidence avoided the failing cases | new adversarial fixtures (`testDeadTrapsSurvive`, `testParamPhiIsNotFolded`, `testDeadPhiKeepsIncoming`), `tests/m9/opt_differential.sh` now also runs `reports/m9/workloads/*.lang` and wraps each compile in `timeout 30`; the trap workloads use dead results | gate rows `opt-differential`, `ssa-opt-tests*`; workloads `dead_trap.lang`, `dead_overflow.lang`, `double_neg.lang` |
| F5 MINOR same-target branch / stale SCCP targets | verifier rejects a branch whose arms share a target (`SSA branch arms must have distinct targets`); branch folding skips phi-edge removal when the surviving edge is the only one; SCCP clears `true_target`/`false_target` | `src/ssa/ssa.cpp`, `src/ssa/opt.cpp` (`sccp`, `constantFold`) |
| F6 MINOR duplicate `src/ssa/opt.cpp` in CMake | duplicate entry removed | `CMakeLists.txt` |
| F7 MINOR global clang-tidy suppression | global `-bugprone-easily-swappable-parameters` removed; two targeted `NOLINTNEXTLINE` comments in `src/ssa/opt.cpp` (`makeInt`, `dropPhiIncoming`) and the existing one in `src/driver/main.cpp` | `clang-tidy` gate row clean with the check enabled |

Behavioural re-check of the seven reviewer probes at O1:

| probe | O0 status | O1 status |
|---|---|---|
| dead `1 / 0` | 132 | 132 |
| dead `INT_MAX + 1` | 132 | 132 |
| dead `-(-INT_MIN)` | 132 | 132 |
| live `-(-INT_MIN)` | 132 | 132 |
| `f(INT_MIN)` with `-(-x)` | 132 | 132 |
| `(1 / 0) * 0` | 132 | 132 |
| `(1 / 0) + 0` | 132 | 132 |
| `phi[param, const]` (previously hung) | builds | builds, terminates |
| dead phi with instruction incoming values | builds | builds, no internal error |

The implementation summary (`M9_IMPLEMENTATION.md`) now describes the trap-preserving DCE
roots, the monotone SCCP lattice and the same-target branch rejection.

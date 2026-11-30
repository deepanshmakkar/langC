# M13 cumulative finding register

Authoritative register for M13 review findings. One stable ID per defect family. Status values: `OPEN`, `FIXED`, `AUTOMATED_VERIFIED`, `INDEPENDENTLY_CLOSED`, `DISPUTED_WITH_EVIDENCE`.

| ID | Source | Severity | Subsystem | Root cause | Remediation | Regression test | Evidence | Status |
|---|---|---|---|---|---|---|---|---|
| M13-C1–m4 | reviewer round 1 | CRITICAL/MAJOR/MINOR | frontend/sema/backend | See detailed register below | All in-scope findings remediated | Debug/Release/ASan/UBSan/GCC gate suites, targeted source/backend fixtures | `reports/m13/gate-debug-ctest.log`, `reports/m13/gate-release-ctest.log`, `reports/m13/reviewer-round2.txt` | INDEPENDENTLY_CLOSED |
| M13-N1 | implementer audit | MAJOR | typed SSA | F32 constant used integer truncation instead of bit-cast | `src/ssa/typed.cpp` bit-casts `float` and `double`; F64 unchanged | `langc_m13_source_backend` scalars check | `reports/m13/source-and-backend.log`, `reports/m13/reviewer-round2.txt` | INDEPENDENTLY_CLOSED |
| M13-N2 | implementer audit | CRITICAL | emitter | `Param` wrote incoming GP/XMM register to stack home but never moved it into the allocated physical unit | `src/backend/x86_64.cpp` emits direct physical moves for GPR and XMM parameters | `langc_m13_source_backend`, full ABI suite | `reports/m13/source-and-backend.log`, `reports/m13/reviewer-round2.txt` | INDEPENDENTLY_CLOSED |
| M13-N3 | implementer audit | CRITICAL | allocator frame | Caller/callee saved-register stack slots overlapped compiler scratch homes | reserve 48-byte push area and align saved scratch homes below it | `langc_m13_source_backend`, stack alignment check, full ABI suite | `reports/m13/source-and-backend.log`, `reports/m13/reviewer-round2.txt` | INDEPENDENTLY_CLOSED |
| M13-N4 | post-commit check | MAJOR | runtime ABI test portability | `fileTests()` assumed `.tmp/` existed in a fresh CTest working directory | create `.tmp/` before opening the test file | `langc_runtime_abi_tests` in all six configs | `reports/m13/postcommit/ctest.log`, `reports/m13/gate-*-ctest-final.log`, `reports/m13/reviewer-round3.txt` | INDEPENDENTLY_CLOSED |

Review rounds and their verdicts are saved under `reports/m13/`. Each finding was mapped to a change, regression test and evidence artifact. Fresh independent review round 2 returned PASS with zero findings.

## M13 reviewer round 1 (del_mx2amn46_y2u6)

VERDICT: NEEDS_CHANGES — CRITICAL 5, MAJOR 8, MINOR 4. Full result: `reports/m13/reviewer-round1.txt`. All findings below were independently closed by fresh reviewer `del_mx2ux0af_rp3v` (`reports/m13/reviewer-round2.txt`).

- [INDEPENDENTLY_CLOSED] M13-C1 — `src/backend/x86_64.cpp:1396-1398`: stray brace/return broke compilation. Correction: removed duplicate tail and kept consistent `const Function&` signatures; fresh builds are green.
- [INDEPENDENTLY_CLOSED] M13-C2 — emitter ignored allocator metadata. Correction: layout-aware `home()`, physical units, frame objects, saved registers and outgoing area are emitted; high-pressure/ABI fixtures pass.
- [INDEPENDENTLY_CLOSED] M13-C3 — degenerate liveness. Correction: instruction-position intervals; distinct live ranges shown by `LANGC_DUMP_BACKEND=allocation`; interference verifier exercised by `langc_m13_machine_alloc`.
- [INDEPENDENTLY_CLOSED] M13-C4 — extern metadata not propagated. Correction: flags/link name carried HIR→MIR→SSA→typed `externals` and backend; source extern fixture compiles/links/runs.
- [INDEPENDENTLY_CLOSED] M13-C5 — bundled roots rejected. Correction: `src/frontend/bundled_modules.cpp` plus `src/frontend/package.cpp` load/qualify M13 core/math modules; bundled fixture compiles/runs.
- [INDEPENDENTLY_CLOSED] M13-M1 — allocator freed by vreg id/used fixed spill width. Correction: expiry by interval end and width-aware slots; verifier checks interference.
- [INDEPENDENTLY_CLOSED] M13-M2 — verifier index mismatch. Correction: index by vreg id and validate call/fixed/frame/alignment.
- [INDEPENDENTLY_CLOSED] M13-M3 — scheduler updated `last_writer` on uses. Correction: only defs update dependencies; scheduler DAG and on/off fixtures pass.
- [INDEPENDENTLY_CLOSED] M13-M4 — frame size ignored layout. Correction: `Layout::frame_size` used by emitter and stack-alignment fixture.
- [INDEPENDENTLY_CLOSED] M13-M5 — no callee-saved save/restore or outgoing area. Correction: emitted from `Layout::saved/outgoing`; ABI suite green.
- [INDEPENDENTLY_CLOSED] M13-M6 — unsafe context absent. Correction: `unsafe_depth_` and E0410; negative fixture checks diagnostic.
- [INDEPENDENTLY_CLOSED] M13-M7 — optimizer hardcoded I32. Correction: scalar-aware value lattice/constant construction and widened scalar regression checks.
- [INDEPENDENTLY_CLOSED] M13-M8 — no M13 fixtures/gate evidence. Correction: `tests/unit/m13_backend_test.cpp`, `tests/m13/machine_alloc_test.cpp`, `tests/m13/source_and_backend_test.sh` registered in CTest; gate logs regenerated.
- [INDEPENDENTLY_CLOSED] M13-m1 — `Layout::scheduled` unset. Correction: driver sets it from `--no-sched`; on/off fixtures agree.
- [INDEPENDENTLY_CLOSED] M13-m2 — DAG text reported latency as height. Correction: `scheduleDagText` emits `latency=`.
- [INDEPENDENTLY_CLOSED] M13-m3 — crossing-call GPRs always spilled. Correction: callee-saved GPR units may remain allocated across calls; caller-saved XMM values spill; source call/loop fixtures pass.
- [INDEPENDENTLY_CLOSED] M13-m4 — `home()` offsets unresolved. Corrected with C2 and verified by allocation dump/fixtures.

## Evidence

- `reports/m13/gate-debug-configure.log`, `reports/m13/gate-debug-build.log`, `reports/m13/gate-debug-ctest.log`: Debug 30/30.
- `reports/m13/gate-release-configure.log`, `reports/m13/gate-release-build.log`, `reports/m13/gate-release-ctest.log`: Release 30/30.
- `reports/m13/gate-asan-ctest.log`, `reports/m13/gate-ubsan-ctest.log`, `reports/m13/gate-asan-ubsan-ctest.log`, `reports/m13/gate-gcc-ctest.log`: 30/30 each.
- `reports/m13/source-and-backend.log`: 26 source/scheduler/ABI/stack/negative checks, 0 failures.
- `reports/m13/mutations.log`, `reports/m13/postmutation-ctest.log`: seeded mutation suite and restored-tree 30/30.
- `reports/m13/reviewer-round1.txt`: original NEEDS_CHANGES verdict; `reports/m13/reviewer-round2.txt`: independent PASS on the implementation tree, 0 findings; `reports/m13/reviewer-round3.txt`: independent PASS on the post-commit N4 fix, 0 findings.
- `reports/m13/postreview-ctest.log`: final Debug 30/30 after reviewer PASS.
- `reports/m13/postcommit/final/{configure,build,ctest}.log`: clean post-commit Debug 30/30 after commit `6882a6d4a33d`.
- `reports/m13/gate-*-configure-final.log`, `gate-*-build-final.log`, `gate-*-ctest-final.log`: post-commit portability fix and reconfigured build IDs; all six configs 30/30.

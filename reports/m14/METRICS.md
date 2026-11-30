# M14 allocator/layout metrics

Evidence: `reports/m14/metrics-current.log`, `reports/m14/fix-*-ctest.log`, `reports/m14/findings-targeted.log`.
Fixtures: pressure (12 i64 locals plus extern add, expected rc=120), branch (expected rc=42), and call/return liveness regression (value defined before call and returned after it, expected rc=7). Modes: default scheduling and `--no-sched`. Linear scan is default; graph coloring is selected by `LANGC_RA=graph`.

| Fixture | Allocator | Mode | Spills | Moves | Iterations | Assembly bytes | Runtime rc |
|---|---|---|---:|---:|---:|---:|---:|
| pressure | linear-scan | default | 9 | 0 | 1 | 4790 | 120 |
| pressure | linear-scan | no-sched | 13 | 0 | 1 | 4910 | 120 |
| pressure | graph-coloring | default | 46 | 0 | 2 | 5938 | 120 |
| pressure | graph-coloring | no-sched | 46 | 0 | 2 | 5938 | 120 |
| branch | linear-scan | default | 0 | 0 | 1 | 1597 | 42 |
| branch | linear-scan | no-sched | 0 | 0 | 1 | 1599 | 42 |
| branch | graph-coloring | default | 0 | 0 | 1 | 1659 | 42 |
| branch | graph-coloring | no-sched | 0 | 0 | 1 | 1659 | 42 |
| call_return | linear-scan | default | 0 | 0 | 1 | 1267 | 7 |
| call_return | linear-scan | no-sched | 0 | 0 | 1 | 1267 | 7 |
| call_return | graph-coloring | default | 0 | 0 | 1 | 1268 | 7 |
| call_return | graph-coloring | no-sched | 0 | 0 | 1 | 1268 | 7 |

F3 correction: linear spill count is the number of nonnegative `Layout::slot` entries, not a boolean. Graph-coloring uses a conservative fixed-point solution on these small fixtures; the comparison is correctness evidence, not a claim that graph coloring produces smaller code. Both allocators agree on runtime results under both scheduling modes and on the call/return liveness regression. CFI and frame layout are authoritative in both allocators.

Six-config CTest after reviewer-finding fixes: Debug 32/32, Release 32/32, ASan 32/32, UBSan 32/32, ASan+UBSan 32/32, GCC 32/32 (`reports/m14/fix-*-ctest.log`).

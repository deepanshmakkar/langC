# M8 baseline (pre-optimizer)

Commit `efcb244` (M8 accepted). Measurements: 2026-11-22, WSL2 kernel
6.18.33.2-microsoft-standard-WSL2, 14 cores, gcc 14.2.0 / clang 19.1.7, release build
(`cmake --build --preset release`). LLVM compilation in the driver uses `clang++ -O0`,
so the numbers below reflect project IR/lowering only, with LLVM optimization disabled.

Workload: `tests/m4/corpus/*.lang` (9 programs). Per program: best-of-5 wall-clock
`langc build`, emitted LLVM IR bytes (`--emit=llvm-ir`), linked binary bytes, and
process runtime/exit status. Raw data: `reports/m9/baseline_m8.tsv`. Script:
`reports/m9/measure_baseline.sh`.

| program | compile ms | IR bytes | bin bytes | run ms | status |
|---|---|---|---|---|---|
| bool_if | 253 | 531 | 15904 | 2 | 7 |
| divzero | 280 | 429 | 16232 | 14 | 132 |
| factorial | 245 | 824 | 16264 | 5 | 120 |
| neg_expr | 197 | 473 | 16232 | 2 | 251 |
| neg_literal | 188 | 399 | 16232 | 3 | 251 |
| neg_local | 183 | 399 | 16232 | 2 | 251 |
| overflow | 180 | 438 | 16232 | 23 | 132 |
| unary_min_trap | 191 | 409 | 16232 | 16 | 132 |
| unit | 279 | 332 | 15904 | 3 | 0 |

Interpretation and limits: the corpus is tiny and dominated by process start-up and
linking, so compile-time deltas under ~10% are noise; IR bytes and instruction counts
are the primary size metric, runtime only meaningful for `factorial` (status 120 = exit
code 5!) and `unit`. Trap programs (132 = SIGILL, 251 = ?) exercise trap paths, not
performance. Later M9 measurements must use the same commit-pinned corpus, add a
larger synthetic IR workload, and report instruction counts alongside bytes.

# M16 release feature matrix

| Feature | Status | Evidence |
|---|---|---|
| Frontend lexer/parser | Supported | tests/frontend, tests/golden |
| Semantic analysis + HIR | Supported | tests/golden/sema |
| Typed SSA + provenance | Supported | tests/unit/ssa_* |
| Optimizer pipeline (M9-M10) | Supported | reports/m9, reports/m10 |
| x86-64 native backend | Supported | tests/m11, tests/m12 |
| ABI/runtime (M12) | Supported | tests/m12 |
| Scheduler + linear scan (M13) | Supported | tests/m13 |
| Graph-coloring allocator (M14) | Supported | tests/m14 |
| Debug info + tools (M15) | Supported | tests/m15 |
| Fuzzing smoke | Supported | tests/fuzz/frontend_fuzz_smoke |
| Benchmark harness | Supported | tests/m16/benchmark.sh |
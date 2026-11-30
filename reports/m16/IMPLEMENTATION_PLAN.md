# M16 implementation plan

Base commit: 639783a (post-M15 acceptance + repo strip).

Scope (bounded per owner "continue to next milestone"):
- Malformed-input fuzzing: extend frontend fuzz smoke (more iterations, broader alphabet).
- Valid-program generation smoke: generate small valid programs and compile/run.
- IR randomization smoke: not implemented (deferred; no IR fuzzer in tree).
- Regression minimization: document manual minimization workflow.
- Benchmark harness: `tests/m16/benchmark.sh` measuring compile time of fixture corpus.
- Release feature matrix: `reports/m16/FEATURE_MATRIX.md`.
- Raw data publication: benchmark results under `reports/m16/`.

Gates: existing 33 CTest tests remain green; new fuzz/bench smoke tests pass.
# M15 profiling workflow (bounded by owner D16)

The original M15 gate requires usable `perf` output and live GDB source stepping. This environment has no `perf`, no GDB, `perf_event_paranoid=2`, and no sudo. Owner `m14065` (D16) records both original requirements as ENVIRONMENT_BLOCKED and authorizes documented commands plus static structural evidence instead. This document does not claim that live profiling or stepping passed.

## Prerequisites for a capable environment

- Linux kernel with `perf_event_paranoid <= 2` for user-space sampling, or root/CAP_PERFMON for wider access.
- `perf` matching the running kernel, `gdb`, and a native `langc` build with `-g`.
- A deterministic program with a bounded loop so the sample window is stable.

## Reproducible commands

```bash
cmake -S . -B build/perf -DCMAKE_BUILD_TYPE=Release
cmake --build build/perf -j2

# Emit native assembly with source mapping and CFI.
build/perf/langc build tests/m15/perf_fixture.lang --backend=native \
  --emit=asm -o build/perf/perf_fixture.s -g

# Build with the same flags used by the driver.
c++ -masm=intel -c build/perf/perf_fixture.s -o build/perf/perf_fixture.o
c++ -pie build/perf/perf_fixture.o build/perf/runtime/liblangc_runtime.a \
  -o build/perf/perf_fixture

# Record a deterministic sample window (requires usable counters).
perf stat -e task-clock,cycles,instructions,branches,branch-misses \
  -- build/perf/perf_fixture
perf record -F 99 -g -- build/perf/perf_fixture
perf report --stdio --no-children
```

If `perf stat` reports `<not supported>` or permission errors, the environment remains ENVIRONMENT_BLOCKED; do not substitute wall-clock timing for profiling counters.

## Static evidence available here

- `tests/m15/tooling_test.sh` verifies `.file`, `.loc` and `.cfi_*` directives in emitted assembly, source/function correspondence for the selected fixture, and stable CLI behavior.
- `reports/m15/DEBUG_INFO.md` records the static structural checks and their limitations.
- `--time-passes` reports compiler pass timing; it is not a runtime profile and is not treated as one.

# M4 round-2 fixes

- R2-01: `src/driver/main.cpp` now prints collected diagnostics once, after the entry-point check. A warning plus E0604 produces one JSON object (one W0001 and E0604) and one human warning block, not two.
- R2-02: `parse_positive_seconds` accepts any positive decimal within `long` without the 86400 cap; overflow is rejected explicitly. `--timeout=86401` is accepted and applied; `--timeout=0` remains rc2.
- R2-03: `tests/unit/ssa_test.cpp` adds entry-out-of-range and phi-value-out-of-range negative cases; `tests/unit/ownership_test.cpp` adds a non-Copy local and `checkDrops` rejection.
- R2-04: `src/driver/main.cpp` distinguishes missing `-o` path (`-o requires a path`) from wrong command (`-o is only valid for build`).

Regression coverage: e2e now 51 checks (duplicate JSON/human diagnostics, large timeout, missing `-o`, unary/negative, real timeout, PIE). Gate 60/60, 9 × 14/14, differential 9/9.

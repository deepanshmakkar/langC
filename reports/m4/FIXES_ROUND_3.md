# M4 round-3 fixes

- R3-01: `tests/unit/ownership_test.cpp` now exercises both `checkBorrowing` and `checkDrops` for the injected invalid instruction and a `Unit` (non-Copy) local. The fix report matches the test file.
- R3-02: `src/driver/main.cpp` saturates the deadline when `--timeout` exceeds the representable steady-clock range. `--timeout=9223372036854775807` runs the quick program instead of timing out immediately; `86401` still works; `0`/non-numeric remain rc2.
- R3-03: `run_child` receives the diagnostic format. Timeout and signal exits emit one schema-v1 JSON object with `E0801` and `primary_span:null` in JSON mode; human output is unchanged.
- R3-04: SSA verification now checks undefined/use-before-def uses in unreachable blocks too (dominance only for reachable blocks). Added an unreachable-block undefined-use regression.

Gate: 60/60 checks, 9 × 14/14, e2e 57/57, differential 9/9.

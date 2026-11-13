# M4 round-1 fixes

All seven M4 round-1 findings were addressed:

- M4-01: `src/llvm/llvm_ir.cpp` emits `call i32 @langc_rt_neg_i32(i32 %vN)`; e2e and differential cover `-5`, `-x`, `-(x+1)`, `-1`, minimum negation.
- M4-02: `tests/m4/differential_test.sh` compares `sema::evaluate` against compiled `run` on a 9-program corpus including values, recursion, control flow and traps; `langc_evaluator_driver` exposes the evaluator result.
- M4-03: `src/ssa/ssa.cpp` verifier bounds-checks phi inputs, checks intra-block def-before-use, and computes reachability by worklist; `tests/unit/ssa_test.cpp` covers undefined, phi and use-before-def cases.
- M4-04: `src/driver/main.cpp` links with explicit `-pie`; e2e inspects a generated executable with `readelf -h` and requires `DYN`.
- M4-05: `src/driver/main.cpp` emits `int main(int argc, char** argv)` wrappers with unused args.
- M4-06: `src/analysis/ownership.cpp` validates the explicit Copy-only borrow/drop subset; `tests/unit/ownership_test.cpp` injects an unsupported construct and requires rejection.
- M4-07: `tests/m4/end_to_end_test.sh` adds negative/unary execution, real `--timeout=1` (124/E0801), and ELF PIE assertion.

Gate after fixes: 60/60 checks, 9 configurations × 14/14, e2e 44/44, differential 9/9.

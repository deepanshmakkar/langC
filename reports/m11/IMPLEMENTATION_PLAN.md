# M11 remediation plan and cumulative finding register

Base: `b542756adbdac5b17e70e6ef660e31f7873dc2fd`. Authorization: user `m01017`. No stage/commit before independent `PASS`.

## Remediation order

1. Complete scalar native execution and exhaustive Machine IR descriptor/verifier/selection tests.
2. Correct fat-reference lowering around logical two-GPR bundles; test construction, pair load/store/copy, projection and pair phi without claiming M12 ABI support.
3. Generate descriptor inventory, native/no-LLVM/assembly/ELF evidence, all required build/check configurations, and a cumulative gap audit.
4. Obtain fresh independent review of the exact diff and evidence; resolve every actionable finding and repeat until `PASS`. Commit only after exact-tree confirmation.

## Register

“Fixed” below means implemented and covered by an automated check. Independent round 5 (`opencode-go/beam-free`, accepted `xhigh`) returned PASS with FINDINGS NONE and closed every item after independently rechecking prior closures and the round 4 fixes.

| ID | Round/source | Severity | Subsystem/root cause | Status | Remediation | Regression/evidence | Independent status |
|---|---|---|---|---|---|---|---|
| M11-001 | initial audit | Major | Operand-form packing used 2 bits/position | Fixed | 6 bits/position; exhaustive legal/illegal-form mutations | `tests/unit/machine_ir_test.cpp`; `reports/m11/unit-verifier-order.log` | Closed: round 5 PASS |
| M11-002 | initial audit | Major | Dominator intersection inserted into an unordered set | Fixed | Explicit intersection loop; CFG dominance regression | `tests/unit/machine_ir_test.cpp` | Closed: round 5 PASS |
| M11-003 | initial audit | Major | Phi destination emitted on multiple predecessors | Fixed | One frame home and one join definition; parallel-copy semantics | native `bool_if`; Machine IR unit tests | Closed: round 5 PASS |
| M11-004 | initial audit | Critical | FatRef treated as one scalar and bundle components reused typed SSA IDs | Fixed | Logical scratch bundle pair, value-to-bundle map, aligned 16-byte slots, pair load/store/copy/phi | `fatSelectorTest`, `fatPhiSelectorTest`; `reports/m11/unit-verifier-order.log` | Closed: round 5 PASS |
| M11-005 | initial audit | Major | Compare/test lacked operation widths | Fixed | Width-bearing instructions; branch loads actual Bool width | native corpus; unit verifier tests | Closed: round 5 PASS |
| M11-006 | initial audit | Major | Unsafe arithmetic/division and incomplete count guards | Fixed | Typed guard CFG, safe substitutes, full unsigned width-count check | `checkedDivisionTests`, selector shift tests; native traps | Closed: round 5 PASS |
| M11-007 | initial audit | Major | Descriptor/CFG/bundle verifier coverage incomplete | Fixed | Metadata, adjacency, widths, fixed masks, tied/early-clobber, precise positional forms, bundle pairing | `tests/unit/machine_ir_test.cpp`; `reports/m11/descriptor-inventory.tsv` | Closed: round 5 PASS |
| M11-008 | initial audit | Minor | Native internal verifier failure could abort the CLI | Fixed | Stable native verification diagnostic and exit 3 | `tests/m11/native_test.sh`; machine unit tests | Closed: round 5 PASS |
| M11-009 | initial audit | Major | No end-to-end native target or generated inventory | Fixed | Native/no-LLVM CTest targets, corpus, inventory and evidence harness | `reports/m11/native-final.log`; `reports/m11/evidence-debug.log` | Closed: round 5 PASS |
| M11-010 | pre-review audit | Critical | A block was considered to dominate itself before instruction-position checks, allowing same-block use-before-definition | Fixed | Compare positions within the defining block; explicit tied-read exception; positive/negative regressions | `tests/unit/machine_ir_test.cpp` verifier tests | Closed: round 5 PASS |
| M11-011 | pre-review audit | Major | Pseudo COPY/FRAME_ADDR reached final assembly and epilogue used `leave` | Fixed | Lower pseudos to MOV/LEA and verify before emission; explicit `mov rsp, rbp; pop rbp; ret` | `tests/m11/native_test.sh`; `tests/m11/evidence.sh` | Closed: round 5 PASS |
| M11-012 | pre-review audit | Major | Variable shift read a 64-bit count from a 32-bit home; BoolNot used bitwise NOT | Fixed | Load count as B32; lower BoolNot to XOR 1 | typed selector/BoolNot assembly tests | Closed: round 5 PASS |
| M11-013 | pre-review audit | Major | Load/store/return/fat-memory widths and offsets were underverified or ignored | Fixed | Width checks and return result width; fat pair emits `[base]` and `[base+8]` | Machine verifier and fat selector tests | Closed: round 5 PASS |
| M11-014 | pre-review audit | Major | Signed/unsigned division shared an opcode plus an unprinted boolean | Fixed | Distinct `idiv`/`div` descriptors and machine opcodes | `checkedDivisionTests`; native division corpus | Closed: round 5 PASS |
| M11-015 | portability audit | Minor | GCC rejected mixed enum/integer conditional operand-form conversion | Fixed | Explicit operand-kind switch | `reports/m11/final-build-gcc.log`; `reports/m11/final-ctest-gcc.log` | Closed: round 5 PASS |
| M11-016 | independent round 4 F1 | Major | Unsigned divide reused stale RDX as the high dividend | Fixed | Zero EDX/RDX after operand loads and before `div`; B32 zero extension and narrow result truncation; assert both widths in division assembly tests | `checkedDivisionTests`; `reports/m11/unit-round4-fixes.log` | Closed: round 5 PASS |
| M11-017 | independent round 4 F2 | Major | Unsigned checked add/sub emitted carry/borrow as `valid_bool` | Fixed | Emit `Cond::Ae`; assert condition polarity for U8/U32/U64 add/sub | `checkedArithmeticTests`; `reports/m11/unit-round4-fixes.log` | Closed: round 5 PASS |
| M11-018 | independent round 4 F3 | Major | Unsigned checked multiply always used 64-bit operands/results and omitted narrow truncation | Fixed | Use B32 for 8/32-bit products, B64 for 64-bit products; conditional zero extension and explicit narrow Trunc; verifier B16 Trunc coverage (typed MVP has no U16) | `checkedArithmeticTests`; `reports/m11/unit-round4-fixes.log` | Closed: round 5 PASS |

## Explicit non-goals (normative later milestones)

- **M12:** SSE2, calling convention, parameters/calls/returns, aggregate ABI, FFI/runtime/core library. Unsupported source constructs produce deterministic native diagnostics; LLVM remains the reference backend.
- **M13:** scheduler, liveness analysis and linear-scan allocation/spills. M11 uses conservative stack homes and fixed scratch registers only; it does not claim allocator coverage.
- **M14:** graph coloring, hardening and performance acceptance.

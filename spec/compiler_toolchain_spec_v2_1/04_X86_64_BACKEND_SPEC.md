# x86-64 Backend and Machine IR Specification v2.1

**Target:** `x86_64-unknown-linux-gnu`, ELF64, x86-64-v1 baseline.  
**Assembler syntax:** GNU `as` Intel syntax (`.intel_syntax noprefix`).  
**Final path:** project SSA -> project Machine IR -> custom codegen -> assembler/linker. LLVM is not used by this path.

## 1. Backend pipeline

```text
verified typed SSA
  -> target lowering / legalization
  -> instruction selection
  -> virtual-register Machine IR (SSA form where practical)
  -> phi elimination / edge-specific parallel-copy insertion
  -> two-address legalization and explicit fixed-register constraints
  -> machine peephole / copy cleanup
  -> dependency-aware local list scheduling
  -> machine liveness / live intervals (computed after scheduling)
  -> register allocation (linear scan, then graph coloring)
  -> spill/reload insertion and frame lowering
  -> physical-register Machine IR
  -> deterministic machine block layout / fall-through and branch simplification
  -> assembly emission
  -> GNU-compatible assembler -> ELF object
  -> system c++ driver + runtime -> PIE executable
```

The implementation may reorder machine preparation steps only if documented and tested. Phi elimination and constraint legalization precede scheduling. A cheap pre-scheduling liveness estimate may inform pressure heuristics; authoritative live intervals are computed after scheduling. Any transformation after allocation must preserve physical constraints and update liveness/CFI as required.

## 2. Target and machine model

- 64-bit little-endian Linux, x86-64-v1 baseline; SSE2 is available. AVX/AVX2/AVX-512 and x87 are not used.
- No vector language types in v1. Scalar `f32`/`f64` use XMM registers and SSE2 instructions.
- ELF64 objects and PIE executables; default code is position-independent.
- System V AMD64 scalar C ABI subset plus the private language ABI in §10.
- The target feature set is explicit in compiler metadata. Unsupported opcodes/features must fail legalization, never silently emit.
- The maintained x86-64 psABI and Intel/AMD ISA manuals are the normative external references for ABI/instruction details; this document defines only the compiler's selected subset. The implementation must record the reviewed psABI commit and exact ISA-manual revision in the release manifest. For x86-64-v1, no instruction requiring an extension beyond the baseline may be emitted.

## 3. Machine IR contract

### 3.1 Machine function/block/instruction

A `MachineFunction` contains blocks, virtual/physical register classes, frame objects, calling convention and target metadata. Aggregate pointers lower to `FrameIndex`/address operands or incoming/outgoing aggregate pointers; there is no aggregate register class. Scalar field extraction loads into GPR/XMM, aggregate copies use proven-size copy sequences/runtime `memcpy`, and zero-sized values generate no data move/load/store. A zero-sized non-unit aggregate may still have an address token for a destructor or ABI pointer argument; it is never dereferenced as bytes. A fat reference is represented in Machine IR by a logical `MachineFatRef` bundle of two GPR virtual registers: data pointer first, `usize` length second. The bundle is not a new register class and cannot be independently split by source-semantic passes; register allocation may allocate/spill its two components separately while preserving the common bundle identity. A spill/reload of either component retains the same bundle and descriptor-operation identity; the machine verifier rejects a use that pairs a data pointer from one bundle with a length from another. Spill slots may be distinct, but the allocator must not permit an intervening aliasing write to expose a partially updated descriptor. A `MachineBasicBlock` has explicit successors/predecessors and ordered instructions. A `MachineInstr` contains:

- Stable opcode ID and explicit operands.
- Explicit register defs/uses and operand roles.
- Implicit register defs/uses (including EFLAGS).
- Tied/early-clobber/fixed-register constraints.
- Memory read/write and ordering effects.
- Call-clobber mask and may-trap flag.
- Frame-index and relocation operands where required.
- Source/debug location and scheduling latency/resource metadata (or `unknown`).

No instruction may be represented only as an arbitrary assembly string. A final `InlineAsm` opcode is not supported.

Normative Machine IR operand algebra:

```text
MachineOperand = VReg(RegClass, VRegId)
               | PhysReg(RegisterUnit, Width)
               | Immediate(SignedOrUnsignedBits, Width)
               | BlockRef(BlockId)
               | FrameIndex(FrameObjectId, Offset)
               | SymbolRef(SymbolId, RelocationKind, Addend)
               | Memory(base?, index?, scale, displacement, width, alignment, alias_tag?)
               | ConditionCode(Cond)
```

Each immutable opcode descriptor defines operand count/order, operand constraints, result defs, explicit and implicit uses/defs, tied and early-clobber constraints, physical register-unit masks, EFLAGS use/def mask, memory effects, call-clobber mask, may-trap behavior, permitted encoding forms, legalizer, scheduling latency/resource metadata and a test ID. Invalid operands fail the Machine IR verifier.

Machine pseudos are separate from encodable opcodes: `PHI`, `COPY`, `ARG_IN`, `RET_PSEUDO`, `CALL_PSEUDO`, `FRAME_ADDR`, `SPILL_LOAD`, `SPILL_STORE` and `DBG_VALUE`. Each pseudo has one mandatory lowering stage and is absent before final assembly emission (debug pseudos may survive only as metadata).

### 3.2 Register classes

- `GPR8`, `GPR16`, `GPR32`, `GPR64` are views of the same physical GPR units; overlapping aliases interfere.
- GPR units: RAX, RBX, RCX, RDX, RSI, RDI, RBP, RSP, R8–R15. RSP is permanently reserved. RBP is reserved in frame-pointer/debug mode and may be allocatable only when frame-pointer omission is enabled and unwind rules permit it.
- Scalar FP uses XMM0–XMM15 with 32/64-bit subregister views. All XMM registers are caller-saved under this ABI subset.
- EFLAGS is modeled as a special physical resource with explicit def/use dependencies; it is never allocated as an ordinary virtual register.
- RIP is not allocatable. Segment registers, x87/MMX and vector registers wider than XMM are unsupported.

### 3.3 Physical register constraints

- `idiv/div`: dividend in RAX (and RDX high half), quotient in RAX, remainder in RDX; divisor is an explicit r/m operand and cannot conflict with clobbered fixed regs. The backend widens 8/16-bit source operations and does not emit 8/16-bit division forms.
- One-operand `mul` reads RAX and defines RDX:RAX; one-operand `imul` has the corresponding fixed result. Two-operand `imul` has an explicit tied destination; three-operand immediate `imul` has a separate destination. The opcode descriptor records the chosen form.
- `cqo` reads RAX and defines RDX; `cdq` reads EAX and defines EDX.
- Variable shifts: count in CL/RCX; destination is tied use-def.
- `setcc`: reads EFLAGS and defines the low byte of a GPR; any later use must normalize/extend as required. High-byte registers AH/BH/CH/DH are never allocated; REX-compatible low-byte names are used where required.
- `cmovcc`: reads EFLAGS, old destination and source; defines destination.
- Calls: clobber RAX, RCX, RDX, RSI, RDI, R8–R11, all XMM0–XMM15 and EFLAGS; preserve RBX, RBP and R12–R15. RSP is restored by the callee.
- Return values use RAX for integer/pointer and XMM0 for scalar float.
- Two-address instructions have an explicit tied destination/use operand. Register allocation cannot treat them as unconstrained three-address instructions.

## 4. Required opcode catalogue

The backend must define, test and lower the following instruction families. Width suffixes are part of the selected machine opcode/operand encoding.

| Machine family | Required instructions | Semantic/constraint notes |
|---|---|---|
| Data movement | `mov` (including assembler-selected `movabs` for 64-bit immediates), `movzx`, `movsx`, `movsxd`, `lea`, `movd`, `movq` | Register, immediate, memory and RIP-relative symbol forms as legal; no memory-to-memory move |
| Integer arithmetic | `add`, `sub`, `imul`, `mul`, `neg`,  `and`, `or`, `xor`, `not` | Tied operands and flag defs modeled; `inc/dec` avoided where carry flag must remain live |
| Division support | `cqo`, `cdq`, `div`, `idiv` | Fixed RAX/RDX effects; legalizer may widen narrow values and insert zero/sign extension |
| Shift/rotate | `shl`, `sal`, `sar`, `shr` | Count immediate or CL; variable count requires CL; source semantics range-check before instruction |
| Compare/test | `cmp`, `test` | EFLAGS def; consumers tracked; flags cannot be clobbered before branch/setcc/cmov; char compares use unsigned conditions |
| Condition result | `setcc`, `cmovcc` | EFLAGS use; low-byte writes normalized to bool 0/1 |
| Control flow | `jmp`, conditional `jcc`, `call`, `ret`, labels | Conditional branch consumes specific EFLAGS; direct external calls may use PLT relocation |
| Scalar SSE2 move | `movss`, `movsd`, `xorps` where valid | Scalar f32/f64 only; use correct upper-lane semantics and avoid claiming vector language support |
| Scalar SSE2 arithmetic | `addss/addsd`, `subss/subsd`, `mulss/mulsd`, `divss/divsd`, `sqrtss/sqrtsd` if stdlib needs it | Strict FP; no FMA; do not introduce reassociation |
| Scalar SSE2 compare | `ucomiss`, `ucomisd` | Unordered NaN cases must be combined with parity flag tests to implement language comparisons |
| Scalar conversions | `cvtsi2ss/cvtsi2sd`, `cvttss2si/cvttsd2si`, `cvtss2sd`, `cvtsd2ss` | Signed conversions directly; unsigned 64-bit and checked float-to-int require explicit legalization sequences/helper routines |
| Stack/frame | `push`, `pop`, `sub/add rsp`, explicit frame teardown (no `leave` in v1) | RSP alignment invariant; frame-pointer policy explicit; red zone disabled |
| Trap/runtime | direct/indirect calls to compiler runtime trap helpers, `ud2` only for compiler-internal impossible paths | Source-defined traps branch to a known runtime abort routine; checked division/remainder and shift-count operations branch to their matching trap helpers on the invalid edge; internal backend invariant failures may use `ud2` |

The compiler must include an opcode description table with operand width/class, encoding form, explicit/implicit defs/uses, tied operands, EFLAGS behavior, memory effects, trap behavior, legalization and test ID for every opcode it emits.

### 4.1 Condition-code mapping and checked operations

- `Cond` is the closed target enum `{E, NE, L, LE, G, GE, B, BE, A, AE, O, NO, S, NS, P, NP}` and every conditional branch/set/cmov descriptor names exactly one member. Integer equality uses `E`/`NE`; signed relational comparisons use `L`, `LE`, `G`, `GE`; unsigned relational comparisons use `B`, `BE`, `A`, `AE`. The descriptor stores the precise condition code and EFLAGS dependency.
- Predicate inversion is a total, tested mapping: `E↔NE`, `L↔GE`, `LE↔G`, `B↔AE`, `BE↔A`, `O↔NO`, `S↔NS`, `P↔NP`. The mapping is an involution (inverse of inverse is the original predicate). No other predicate may be inverted by the layout pass.
- `ucomiss/ucomisd` set `ZF=PF=CF=1` for unordered NaN operands. Implement `==` as `ZF && !PF`; `!=` as `!ZF || PF`; `<` as `CF && !PF`; `<=` as `(CF || ZF) && !PF`; `>` as `!CF && !ZF && !PF`; `>=` as `!CF && !PF`. `ord` is `!PF`; `uno` is `PF`. The selector must not map a source comparison to a condition that treats NaN as ordered.
- Signed checked add/sub/multiply/negate use overflow detection (`OF`); unsigned add/multiply use carry/overflow as appropriate; unsigned subtraction uses borrow (`CF`). A checked result's `valid_bool` is the inverse of the failure condition; the false path branches to the language trap helper.
- Division by zero and signed minimum divided by `-1` are checked before `div/idiv` and branch to the language trap helper. Hardware divide exceptions are not the source-level trap mechanism. Narrow divisions are widened through a documented, tested sequence.
- Shift counts are checked against the original source integer value before x86's count masking can apply. A valid variable count is moved to `CL`; invalid/negative counts trap.
- Checked FP-to-integer conversion checks NaN and the exact truncation-validity interval before `cvtt*2si`. For unsigned 64-bit conversion, use a tested split-path or runtime helper; do not rely on the x86 indefinite result or signed-only conversion as a language value.

### 4.2 Normative operand-form subset

Only the following forms may be emitted; any other x86 encoding is outside v1. Width is explicit in the Machine IR opcode/descriptor.

| Family | Legal v1 forms | Restrictions |
|---|---|---|
| `mov` | GPR↔GPR, immediate→GPR, memory↔GPR; XMM↔XMM, memory↔XMM for scalar FP | No memory→memory; no 64-bit immediate→memory; use scratch GPR for legalization where required |
| `movzx`/`movsx` | 8/16-bit GPR or memory source to 16/32/64-bit GPR destination | Source narrower than destination; signedness explicit |
| `movsxd` | 32-bit GPR/memory to 64-bit GPR | Sign extension only |
| `lea` | 64-bit GPR destination, base/index/scale/displacement memory expression | Scale 1/2/4/8; RIP-relative symbol form only for supported relocations |
| Integer ALU | `add/sub/and/or/xor`: r/m with GPR or immediate; `imul`: 2- and 3-operand forms; `neg/not`: r/m | Explicit destination use/def and flag behavior; immediate encoding constraints enforced by legalizer |
| Fixed multiply/divide | One-operand `mul/imul/div/idiv` with implicit RAX/RDX; `cqo/cdq` | Exact signedness/width and implicit defs/uses declared in descriptor |
| Shifts | `shl/sal/sar/shr` with immediate or CL count | Destination tied use-def; CL fixed constraint for variable count |
| Compare/test | `cmp/test` r/m with GPR/immediate where encodable | EFLAGS def; no memory→memory |
| Conditional result | `setcc` to low-byte GPR; `cmovcc` with register/memory source and 16/32/64-bit GPR destination | High-byte registers forbidden; flags dependency explicit |
| Control flow | Direct/indirect `call`, `ret`, `jmp`, short/near conditional branches | Indirect target in GPR/memory; relocs limited to local PC-relative and external PLT calls |
| Scalar SSE2 | `movss/movsd`, `movd/movq`, `xorps` for register zeroing only, `add/sub/mul/div/sqrt` scalar forms, `ucomiss/ucomisd`, `cvtsi2ss/cvtsi2sd`, `cvttss2si/cvttsd2si`, `cvtss2sd/cvtsd2ss` | XMM operands plus legal GPR/memory forms; no packed vector arithmetic, AVX or x87 |
| Stack/frame | `push/pop` GPR, `sub/add rsp, imm`, explicit `mov rsp,rbp` / `pop rbp` frame teardown | RSP alignment, red-zone and frame rules in §8; `leave` is not emitted |

The opcode descriptor table is generated/validated from these forms and is exhaustively unit-tested for legal/illegal operand combinations. `xorps` is permitted only to zero an XMM register and may not be used as an arithmetic substitute. The compiler must not fall back to emitting free-form assembly strings.

## 5. Instruction selection and legalization

### 5.1 Selector

Lower `fn.addr` and local `global.addr` to RIP-relative `lea` with an appropriate local relocation; lower `stack.addr`/aggregate subobject addresses to frame-index address calculations. Aggregate `make`/`insertvalue` become ordered field stores or proven-size copies; aggregate returns/arguments use the private ABI pointers. `ref.to.raw`, `ptr.qualify`, `ptr.reinterpret.unsafe`, `ptr.to.int.unsafe` and `int.to.ptr.unsafe` preserve the 64-bit pointer/address bit pattern and require no arithmetic instruction beyond any needed register copy/coalescing; they must not create runtime validity or provenance checks. The two pointer/integer operations are `usize`-only. Start with a documented tree/DAG pattern selector over short expression trees and direct patterns for control flow/calls. Every SSA opcode must have either a lowering sequence or an explicit unsupported diagnostic in development builds. Final release may not leave a reachable supported-language opcode unlowered.

### 5.2 Integer legalization

- Normalize narrow scalar values at definition/use boundaries using sign- or zero-extension as required; do not rely on unspecified upper register bits.
- Use width-appropriate add/sub/compare operations for 8/16/32/64-bit operands. Narrow checked multiply may widen to 16/32-bit or 32/64-bit temporaries and explicitly check destination range.
- Signed/unsigned comparisons select distinct conditions (`jl/jle/jg/jge` vs `jb/jbe/ja/jae`).
- Checked signed add/sub uses OF; checked unsigned add uses CF and unsigned subtract uses borrow/CF semantics. Multiplication uses `imul` overflow where valid or a widened/high-half sequence. Any check branches to the runtime trap path.
- Division/remainder guards zero and signed-minimum / -1 before `div/idiv`; use the fixed RAX/RDX sequence. For narrow widths, normalize into a wider register and validate the language-width result.
- Shift count is u32 and must be checked against the operand width before x86's masked-count behavior is reached. Variable shifts use CL; immediate shifts use the immediate encoding.
- Unsigned 64-bit integer-to-float and checked float-to-u64 conversions use a tested expansion or a compiler runtime helper. Helpers must follow precisely specified rounding/range rules; no host-language undefined conversion may be used.

### 5.3 Floating-point legalization

- Use scalar SSE2 instructions only. No x87 or FMA.
- `ucomiss/ucomisd` sets ZF/PF/CF for equal/unordered/less-than. Lower `==` as `(sete AND setnp)`; `!=` as `(setne OR setp)`; `<` as `(setb AND setnp)`; `<=` as `((setb OR sete) AND setnp)`; `>` as `seta`; `>=` as `setae`. Apply identically to f32/f64 and test NaNs, infinities and signed zero. The exact boolean combination is materialized with flag-consuming instructions before EFLAGS is clobbered.
- Do not change rounding, NaN, infinity or signed-zero behavior. Constant folding uses the language reference semantics, not unqualified host FP behavior.
- Float-to-int conversions check NaN, infinity and representable range before conversion; out-of-range results branch to trap.

### 5.4 Addresses, fat references and bounds

- Safe array/slice indexing performs a `bounds.check(base-provenance, index, length)` before address formation. `base-provenance` is verifier-only metadata and is not emitted as an instruction operand. Machine code compares the full 64-bit unsigned `usize` index and length (`cmp` followed by an unsigned-below branch); only the in-range successor is associated with the matching verifier `BoundsProofId`, which is tied to the exact base provenance and exact SSA index/length operands. The out-of-range successor branches to the bounds trap and cannot reach `element.addr`/`slice.element.addr`. No scaled address or element memory access is formed before the guard succeeds.
- `slice.from.array` lowers to the array place address (the first-element address for `N > 0`, or its suitably aligned zero-length address token for `N == 0`) plus immediate `N`; a shared or mutable slice coercion changes only the bundle's mutability/type metadata and retains the same borrow provenance. No element load is performed during unsizing.
- `string.literal` emits an immutable `.rodata` byte sequence and forms a `MachineFatRef` using a RIP-relative `lea` into a `ptr<u8,const>` plus an immediate UTF-8 byte length. No trailing NUL is emitted or assumed.
- `fatref.load`/`fatref.store` lower to two 64-bit loads/stores at descriptor offsets 0 and 8. The descriptor is 16 bytes, 8-byte aligned. The compiler-side `CarrierId`/`RegionId`/loan metadata is not stored in the descriptor and is propagated by the typed memory/ownership model; it emits no extra machine words. Both word accesses form one indivisible logical descriptor operation for alias/effect tracking, verification and scheduling: a scheduler may interleave independent instructions but cannot separate either access from the descriptor operation in a way that permits an intervening aliasing write or an observable partial state. Pair components retain their common `MachineFatRef` identity across scheduling, allocation and spills.
- `fatref.data` and `fatref.length` select the corresponding GPR component for compiler-internal lowering only; for `&str`, the data component is `ptr<u8,const>`; they do not independently create a source-visible pointer or reference value. `element.addr` and `slice.element.addr` consume the exact `BoundsProofId`, exact checked index and matching base provenance. They use the typed array/fat-reference base and the checked index, then scale by `sizeof(T)`; safe array/slice element types are sized and non-zero-sized under the v1 array/slice element rules. The result pointer qualifier is `const` for shared references and `mut` only for an exclusive mutable slice/array place.
- Address selection uses `lea` for arithmetic where valid; memory operands are restricted to legal base/index/scale/displacement forms.
- `inbounds` is not a machine-level promise by itself; address formation must be justified by the source/IR proof metadata.

## 6. Register allocation

### 6.1 Linear scan baseline

Implement linear scan first. Compute live intervals after scheduling; model register units, classes, fixed constraints, call clobbers and precolored physical values. Split intervals at calls/constraints as needed. Spill decisions use next-use/interval-end plus loop-weighted use cost. Spill slots have target alignment and typed size.

### 6.2 Graph-coloring flagship allocator

Implement iterated graph coloring separately after linear scan works:

1. Build interference graph from machine liveness, with register-unit aliasing and class constraints.
2. Add precolored nodes/fixed physical constraints.
3. Build move preferences for copy coalescing.
4. Simplify using degree vs available colors; freeze moves where coalescing is unsafe.
5. Coalesce conservatively (Briggs/George-style criterion) without merging interfering or incompatible-class nodes.
6. Select spills using estimated dynamic cost: weighted uses/defs by loop depth, rematerialization opportunity, live-range length and reload/store cost.
7. Rewrite spilled values to reload/store virtuals/slots, split live ranges and iterate allocation.
8. Assign colors, insert copies for remaining preferences and remove redundant moves.
9. Verify no two interfering values share overlapping register units and all fixed constraints are satisfied.

Calls use explicit clobber masks. Live values crossing calls must be in preserved registers or spilled/reloaded. Callee-saved registers used by the function are saved/restored. Report spills, copies, frame size, code size, compile time and runtime; graph coloring is not assumed to beat linear scan on every workload.

### 6.3 Register-allocation correctness contract

- Compute authoritative liveness after scheduling and all pseudo/phi/two-address transformations. Live intervals may be split; holes are represented or conservatively filled.
- Register aliases are modeled by physical register units, not textual names. A 64-bit register and its overlapping 32/16/8-bit views interfere. High-byte registers are permanently unavailable.
- Precolored values, fixed operands, tied operands, early-clobber outputs and implicit RAX/RDX/RCX constraints are represented before coloring. Unsatisfied constraints must be legalized or spilled, never emitted.
- A value live across a call may occupy only a register preserved by that call descriptor or a spill slot. Callee-saved registers used by the function receive save/restore slots and valid CFI updates.
- Spill rewriting creates reload/store virtuals and slots, then reruns liveness/allocation until conflicts disappear or a bounded ICE is reported. Constants and addresses may be rematerialized only when exact and relocation-safe.
- Post-RA verification checks register-unit interference, fixed/tied constraints, call clobbers, spill-slot bounds/alignment, callee-save preservation, stack alignment and frame-index elimination.

## 7. Local instruction scheduler

Required for flagship release, bounded to a single basic block.

- Build a dependency DAG using register data dependencies, memory alias/effect dependencies, call barriers, branch ordering, flags dependencies, fixed-register constraints and explicit trap-order edges. The scheduler may reorder only instructions within one basic block and only when every dependence is preserved.
- Preserve source-visible trap order: potentially trapping operations remain ordered relative to one another and to observable side effects unless the compiler proves reordering cannot change the first observable trap/side-effect behavior.
- Use a deterministic list scheduler. Priority considers critical-path latency and estimated register pressure. Unknown latency receives a conservative fixed cost.
- Do not schedule across basic-block boundaries in v1.
- Recompute liveness after scheduling. Schedule only before register allocation.
- Benchmark scheduled and unscheduled output and report both; do not claim benefit without measurement.

### 7.1 Machine block layout and branch optimization

A deterministic machine-block layout pass is required before assembly emission. It runs after instruction scheduling and register allocation, when machine CFG edges are final; it may change physical block order and branch form but may not move ordinary instructions across block boundaries.

- Place the entry block first. Order remaining blocks using deterministic reverse-postorder traversal, with original stable `BlockId` as the tie-breaker for otherwise unordered successors. Loop headers must precede their natural-loop bodies when the CFG admits that ordering; irreducible components use the same deterministic traversal rule.
- Select a conditional branch's fall-through successor from the chosen layout. Invert the condition-code predicate using the complete inverse table in §4.1 when that makes the other successor the fall-through, and omit an unconditional jump when its target is the next laid-out block.
- Remove only semantically redundant unconditional branches and branch-to-next-block transfers. Do not thread branches or merge blocks unless the CFG transformation is separately verified and source/debug locations remain valid.
- Emit only x86-64-v1-supported conditional/unconditional branch forms. Local-label branch relaxation may be delegated to GNU `as`; the emitted source and resulting object must be checked for valid relocations and range. A code object that cannot be represented by supported relocation/branch forms must fail with a deterministic backend diagnostic rather than truncate a displacement.
- Preserve condition-code dependencies: predicate inversion is metadata-level and must not introduce a flag clobber between compare/producer and branch. Update machine CFG and debug block order consistently.

Required layout tests cover both successor fall-through choices, predicate inversion, jump-to-next deletion, loops, irreducible CFGs, deterministic tie-breaking, long branches/relocations and equivalence of pre/post-layout execution.

## 8. Stack frames and function lowering

- RSP is 16-byte aligned immediately before each `call`; on callee entry it is 8 modulo 16 after return address push.
- Construct a complete outgoing argument area; do not model stack arguments as naïve independent pushes.
- Disable the red zone in v1.
- Debug builds preserve RBP as frame pointer. Omit-frame-pointer is optional only after valid call-frame information and stack traces are verified.
- Stack frame contains fixed locals, spills, saved callee-saved registers, outgoing call area and alignment padding. Frame layout is deterministic.
- All exits restore callee-saved registers and RSP exactly.
- No dynamic stack allocation (`alloca` from source) in v1.

## 9. ELF, symbols, relocations and link

- Emit GNU assembler Intel syntax, `.text`, `.rodata`, symbol visibility, alignment directives, `.note.GNU-stack` (non-executable stack) and source/call-frame metadata.
- Default output is PIE-compatible. Use RIP-relative local code/data references and PLT-compatible calls for external functions. External data declarations are not in the v1 grammar; GOT-based external-data access is deferred. The only supported external symbol references are function symbols declared through the C FFI subset.
- Internal language symbols use deterministic package-local mangling with a fixed `_L1` prefix, length-prefixed UTF-8 module/name components and a canonical monomorphization type encoding; the exact byte grammar is specified in §9.1. The mangling is stable within v1 object files but is not a cross-version public language ABI. `extern "C"` declarations and exports use unmangled source names.
- Assemble to ELF64 object with system GNU-compatible assembler; link through system `c++` driver with PIE and the C++20 runtime support library (compiled as PIE/PIC-compatible code). Link `libm` only if selected math wrappers require it. Do not directly invoke `ld` as the default hosted link path because startup objects and system libraries are required.
- A direct ELF object writer is stretch scope. Tests inspect ELF class/machine/type, symbols, sections and relocations.

### 9.1 Internal symbol mangling

For a non-generic function, encode `_L1M<module-component-count>_<component-length>_<component-hex>...F<name-length>_<name-hex>`. For a monomorphized generic instance append `G<canonical-type-encoding-length>_<canonical-type-encoding-hex>`. Hex is lowercase over UTF-8 bytes; lengths are decimal byte counts without leading zeroes. Components are the normalized module path segments. Type encoding is deterministic and recursively encodes primitive IDs, nominal definition IDs, generic arguments, arrays and function signatures. The definition ID is the declaring module path plus declaration name, not source line/offset. Any collision after encoding is an ICE and blocks output. This is an internal v1 object naming rule, not a promise of stable cross-version linking.

## 10. Calling conventions

### 10.1 Private language ABI

- Scalar/pointer arguments use the scalar System V register assignment and stack-area layout described in §10.2. Hidden arguments and aggregate pointers participate in INTEGER-register allocation in their normative lowered order. For any lowered arguments assigned to memory, the callee-visible area is ordered by the memory-assigned subsequence in lowered/source order: the first memory-assigned argument is at `[callee_rsp+8]`, and each subsequent memory-assigned argument is at the next higher 8-byte slot. The ABI describes stack passing as a conceptual right-to-left push, which yields this final address order. The compiler must reserve the complete outgoing area rather than emit naïve independent pushes; it may populate the reserved slots in any order, provided the final layout and alignment are correct. Alignment padding is at the high-address end.
Every by-value aggregate parameter (struct, enum, tuple, array, `String`, `Vec`, closure environment) and every fat-reference parameter (`&[T]`, `&mut [T]`, `&str`) is lowered to a pointer to caller-materialized aligned storage. A fat-reference descriptor is exactly 16 bytes/8-byte aligned: data pointer at offset 0, `usize` length at offset 8. The caller materializes this descriptor and passes one pointer in the INTEGER argument sequence; it does not pass pointer and length as two independent ABI arguments. The callee loads the pair as one logical reference carrier. `CarrierId`, `RegionId`, mutability and loan relationships are compile-time metadata supplied by the language signature and per-call ownership mapping; they are not additional ABI bytes. Each callee parameter receives a fresh local carrier linked to the abstract signature region, and returned descriptors are interpreted using the caller's signature-derived region mapping. A source-level `unit` parameter is erased and consumes no register or stack slot. `never` is not permitted as a parameter type. Thin references (`&T`, `&mut T`) and raw/function pointers are scalar pointer arguments. A closure value is an aggregate under this ABI; when invoked, its code pointer is the indirect callee target. Its environment pointer is a hidden argument. Hidden argument order is normative: aggregate/fat-reference-return `sret` pointer first when present, closure environment pointer second when present, then explicit source parameters in source order (with `unit` parameters erased). For `Copy`, caller copies; for non-`Copy`, caller moves ownership. Callee owns each by-value aggregate parameter for the call and drops it on normal exits unless moved onward. A fat reference is a Copy source value only for shared references; `&mut [T]` transfers the exclusive carrier and its loan identity.
- Every aggregate or fat-reference return uses a hidden caller-provided result pointer as the first lowered INTEGER-class argument, before any closure environment pointer or explicit parameter. A fat-reference return writes its data pointer and length to descriptor offsets 0 and 8, respectively; caller receives the logical pair and corresponding lifetime contract. Aggregate field extraction/insertion and enum tag/payload operations use the address-only storage model defined in the IR specification; no aggregate is assigned a GPR/XMM virtual register. Callee initializes result storage before normal return; ownership transfers to caller. `unit` has no return value; `never` has no normal return.
- This is a private compiler ABI, not C ABI aggregate compatibility. Aggregate layout and lowering are fixed by the language layout rules, not by the host C++ ABI. Each aggregate argument consumes one INTEGER-class pointer slot in source parameter order; the hidden `sret` pointer, when present, consumes the first INTEGER-class slot; a closure environment pointer, when present, consumes the next INTEGER-class slot. A caller-provided `sret` object must be distinct from every argument object and have the required alignment. Copy aggregates are copied into caller-owned argument temporaries; non-Copy aggregates are moved into those temporaries. The callee drops each owned aggregate parameter on all normal exits unless it is moved onward.

### 10.2 Supported scalar System V AMD64 C ABI

Supported C types: exact-width signed/unsigned integer scalars, `intptr_t`/`uintptr_t`, `float`, `double`, `_Bool` and raw pointers. A C `void` return maps to language `unit`; C `void` parameters do not exist and source-level `unit` parameters are rejected for `extern "C"` functions. `_Bool` is normalized to exactly 0 or 1 on entry and return. `bool` maps to C `_Bool`; language `char` is not C `char` and is excluded. `char`, strings/slices, enums, closures, generics, variadic functions and by-value aggregates are rejected. `repr(C)` structs cross only by pointer.

- INTEGER-class arg registers in order: RDI, RSI, RDX, RCX, R8, R9.
- SSE scalar arg registers in order: XMM0–XMM7. INTEGER and SSE banks advance independently.
- If an argument's required register class is exhausted, that argument is assigned to the stack argument area. INTEGER and SSE register banks are allocated independently in source-parameter order. After register assignment is complete, consider only the subsequence of arguments assigned to memory, retaining their original source-parameter order. At callee entry, the first argument in this memory-assigned subsequence is at `[callee_rsp + 8]`; each subsequent memory-assigned argument occupies the next higher 8-byte slot (`[callee_rsp + 16]`, `[callee_rsp + 24]`, and so on). Thus, memory arguments appear in source order at increasing addresses. The psABI describes the memory arguments as pushed right-to-left; because the stack grows downward, the first memory-assigned argument ends up immediately above the return address and later memory-assigned arguments occupy successively higher addresses. The compiler may implement this with a preallocated outgoing area and stores in any order; only the final callee-visible layout is normative. Each scalar stack argument occupies one 8-byte slot; its value is placed in the low 1/2/4/8 bytes according to type and padding bytes are unspecified. Any alignment padding is placed at the high-address end of the outgoing argument area, after the last memory-assigned argument, not between scalar slots. The caller constructs the complete outgoing area before `call` and ensures RSP is 16-byte aligned immediately before the call. This is a memory-layout rule; it does not change independent INTEGER/SSE register allocation. The implementation must be fixture-tested against the maintained psABI and GCC/Clang, not only this summary.
- Scalar integer/pointer returns use RAX; scalar float returns use XMM0. Narrow integer/bool values are normalized by generated code; `_Bool` is 0 or 1 at the language boundary.
- Caller-saved GPRs: RAX, RCX, RDX, RSI, RDI, R8–R11. Callee-saved GPRs: RBX, RBP, R12–R15. RSP restored. XMM0–XMM15 and EFLAGS are caller-saved in this selected subset. The direction flag must be clear on entry/return; generated code never sets it. Code does not modify callee-saved MXCSR control bits or the x87 control word.
- Variadic calls/definitions are rejected. C++ exceptions/unwinding across the boundary are unsupported.

Do not claim full psABI support. The maintained x86-64 psABI is authoritative and must be pinned/reviewed for the project release.

### 10.3 Hosted executable entry wrapper

The platform C runtime retains the process entry point. For hosted executable output (`build --emit=exe` or `run`), the compiler emits a C ABI symbol `main(int argc, char** argv)` that calls the uniquely resolved, mangled source entry function defined by Language Spec §16. The source function has no parameters. For `fn main() -> i32`, the wrapper returns that result; for `fn main() -> unit`, it returns zero. Linux exposes the low eight bits as the process status. The wrapper is not emitted for object/assembly/IR output, and `test` supplies its own dispatcher. The source-level language entry point is not itself the platform process entry symbol.

## 11. Debug information and profiling

- Preserve source locations through all IR levels.
- Emit DWARF line tables and call-frame information sufficient for GDB line stepping and stack inspection on supported optimized/unoptimized examples.
- Full DWARF variable location/type/scope metadata is a later enhancement; line tables alone do not imply full variable inspection.
- Debug builds retain frame pointers and stable symbols. Profiling builds retain symbols and valid unwind/frame information.
- Provide tested `perf` instructions and a small profileable benchmark.
- LLDB support is best-effort until independently tested.

## 12. Backend verification and acceptance

The Machine IR verifier checks opcode operand count/class/width, defs/uses, tied constraints, implicit effects, call clobbers, branch targets, frame indices and legal memory forms. Post-RA verifier additionally checks physical register units, interference, spills, callee-save preservation and ABI constraints.

Required tests:

- Every emitted opcode and width.
- Signed/unsigned comparisons and arithmetic overflow boundaries.
- Div-by-zero and signed min/-1 for every integer width.
- Shift count 0, width-1, width and above-width.
- NaN comparison truth table.
- Fixed-register division and variable shifts.
- Register pressure/spill stress, calls inside loops and recursion.
- Scheduler dependency preservation and schedule on/off equivalence.
- Stack alignment, callee-saved registers, mixed INTEGER/SSE arguments and stack overflow of each arg bank.
- FFI both directions, symbol visibility, external-function PLT relocations and PIE/ASLR execution.
- Debug stepping/stack inspection and baseline x86-64-v1 feature testing.

The custom backend is complete only when it compiles the supported flagship subset without LLVM, passes all conformance suites and generates inspectable, reproducible native output. The block-layout/branch pass must have deterministic output and differential execution tests; its performance effect is reported separately from instruction scheduling.

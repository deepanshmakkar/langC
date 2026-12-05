# Intermediate Representation and Optimization Specification v2.1

**Purpose:** Freeze the compiler's target-independent IR contract, instruction semantics, verifier and optimization API. The exact C++ class layout is implementation-defined; the semantics below are not.

## 1. Pipeline and ownership boundary

```text
AST -> typed HIR -> monomorphized HIR -> MIR -> move/borrow analysis
    -> drop elaboration -> typed SSA IR -> optimized typed SSA IR
    -> LLVM IR (reference path) OR x86-64 Machine IR (native path)
```

- **AST:** syntax and source spans only; never an optimization representation.
- **HIR:** resolved names/types, explicit conversions, desugared constructs and generic templates.
- **MIR:** mutable places, local storage, moves, borrows, initialization and drop scopes; ownership checks occur here.
- **Typed SSA IR:** target-independent values/instructions, explicit control flow and memory effects; all source ownership has been resolved and drops are explicit.
- **Machine IR:** target-specific opcode, operand, fixed-register and implicit effect representation.

The lowering order is binding. No backend may bypass semantic analysis, borrow checking or drop elaboration.

## 2. Typed SSA data model

### 2.1 Function and block

A function contains a signature, linkage/calling convention, typed parameters, ordered basic blocks and source metadata. Every block has a stable `BlockId`, a list of non-terminator instructions and exactly one terminator. Every function has one designated entry block. Branch targets must belong to the same function.

### 2.2 Values and constants

- Every non-constant scalar SSA value has a unique `ValueId`, one defining instruction and one canonical type. `ValueId`s represent scalar, raw/thin-reference pointer or function-pointer values. A fat reference is a logical `FatRefValue` bundle `{ data: ValueId<ptr<T,q>>, length: ValueId<usize>, kind, mutability, CarrierId, RegionId }`, where `q=const` for shared references and `q=mut` for exclusive references; it is not a single scalar `ValueId`, not a user aggregate and not independently splittable at the source level. Its two component definitions must dominate every use of the bundle. A fat-reference phi is represented by a paired data-pointer phi and length phi with identical incoming edges and one shared bundle identity. Aggregates are otherwise address-only and are represented by typed pointers to storage; they never occupy an SSA value or machine register. `unit` has no SSA value. A zero-sized non-unit aggregate still has a typed address-only place when needed for initialization, borrowing, ABI passing or destruction.
- Constants are immutable uniqued constant objects (not instructions) and have explicit target-independent types.
- No `undef`, poison, implicit uninitialized value or untyped integer exists in this IR.
- A use must be dominated by its definition. Phi operands are checked on their incoming edge.
- The type table includes scalar, thin pointer/reference, fat-reference descriptor, array, tuple, struct, enum, function and unit forms as permitted by the language. Aggregates (arrays, tuples, structs, enums, `String`, `Vec` and closure environments) are represented by typed pointers to frame objects, caller-provided argument/result objects or immutable globals. Fat references are represented in SSA as the paired scalar bundle above; when stored in a MIR local or passed/returned through the private ABI, their 16-byte descriptor storage is addressed explicitly. A zero-sized non-unit aggregate may still have a non-null aligned sentinel/address token when borrow, ABI or destructor semantics require one; no byte load/store is permitted for a zero-sized object.

### 2.3 Instruction schema

Every instruction record contains: opcode, result value(s), operand list, result/operand types, source location, explicit effects, may-trap bit, memory effect and any proof metadata. Instructions do not infer semantics from C++ implementation details.

## 3. Complete v1 SSA instruction catalogue

The table defines semantic families. Concrete opcode names are normative; an implementation may share C++ classes but must preserve the distinct operations. Aggregate construction and field access operate on explicit destination/source addresses. `aggregate.make` initializes a fresh destination object; `extractvalue` reads a scalar field or computes a pointer to an aggregate subobject; `insertvalue` writes a field in a uniquely owned destination object and does not implicitly clone the aggregate. Unit fields are evaluated in source order but contribute no operand or byte store. A unit enum payload (for example `Result<(), E>::Ok(())`) is represented in variant metadata and discriminant only; `enum.make` receives no payload operand and `enum.payload` returns no SSA value after a matching-variant proof. A zero-sized non-unit field with `needs_drop(T)` contributes an address-only place token so its initialization/drop state is retained; other zero-sized fields contribute layout metadata but no data operand or byte store. For compiler-generated closure environments only, captured reference fields are initialized, moved and dropped with typed reference operations: thin-reference fields preserve their carrier/loan metadata, while fat-reference fields use `fatref.store`/`fatref.load` on their descriptor storage. `aggregate.move` of a closure environment transfers these field metadata records together with the corresponding bytes; it is not a generic byte copy. Any closure-environment field operation that cannot preserve reference metadata is rejected by the verifier. Aggregate-valued branches use a common destination object initialized on each incoming edge; aggregate values never enter `phi`.

| Family | Required opcodes | Result / operands | Required semantics |
|---|---|---|---|
| Integer constants | `iconst` | integer result / bit pattern | Exact width and signedness are part of type |
| FP constants | `fconst` | f32/f64 result / IEEE bit pattern | Preserve NaN, infinities and signed zero |
| Other constants | `bconst`, `charconst`, `nullconst` | typed result | Null only for raw pointer; valid Unicode scalar for char |
| Integer checked arithmetic | `iadd.checked`, `isub.checked`, `imul.checked`, `ineg.checked`, `uadd.checked`, `usub.checked`, `umul.checked` | `(value, valid_bool)` | `valid_bool` is true when no overflow; false edge traps |
| Integer wrapping arithmetic | `iadd.wrap`, `isub.wrap`, `imul.wrap`, `ineg.wrap`, `uadd.wrap`, `usub.wrap`, `umul.wrap`, `uneg.wrap` | integer result | Modulo-2^N bit-pattern arithmetic |
| Integer division/remainder | `sdiv.checked`, `srem.checked`, `udiv.checked`, `urem.checked` | `(integer value, valid_bool)` | `valid_bool` is false for divide-by-zero and signed minimum / -1; false edge takes the matching trap path |
| Integer bitwise | `and`, `or`, `xor`, `not` | integer result | Fixed-width bit operations |
| Boolean logic | `bool.not`, `bool.eq`, `bool.ne` | bool result | Logical operations; distinct from integer bitwise `not` |
| Character and pointer compare | `char.icmp`, `ptr.eq`, `ptr.ne` | bool result | Character compares Unicode scalar values; raw pointers compare only equal/not-equal and must have identical pointee/qualifier type |
| Pointer conversions | `ref.to.raw`, `ptr.qualify`, `ptr.reinterpret.unsafe`, `ptr.to.int.unsafe`, `int.to.ptr.unsafe` | pointer/`usize` result | `ref.to.raw` accepts only references to sized data types and yields `*const T` from `&T`, or `*mut T`/`*const T` from `&mut T`; `ptr.qualify` only weakens `*mut T` to `*const T` with identical `T`; unsafe reinterpretation accepts raw `ptr<T,q>` to raw `ptr<U,q2>` for sized v1 pointees or opaque `unit`; pointer/integer conversion is restricted to `ptr<T,q>` ↔ `usize`. Unsafe forms carry the unsafe-checked HIR origin and do not manufacture validity/provenance proofs |
| Shifts | `shl.checked_count`, `ashr.checked_count`, `lshr.checked_count` | `(integer value, valid_bool)` / lhs T, count exactly u32 | `valid_bool` is false when count >= lhs bit width; check full u32 before target-width lowering; signed right arithmetic, unsigned logical; left shifts discard shifted-out bits |
| Bounds | `bounds.check` | verifier-only base-provenance token + `ValueId<usize>` index + `ValueId<usize>` length → `valid_bool` | Proof-only guard: produces a unique `GuardId` with `GuardKind::Bounds`; only the true edge of the `cond_br` consuming that exact `valid_bool` creates a `BoundsProofId` bound to the exact base-provenance token and the exact index/length `ValueId`s; the token is compile-time metadata and is not a runtime operand; no element address may be formed without that proof |
| Integer compare | `icmp` | bool / predicate + same-width integer operands | Predicates `eq`, `ne`, `slt/sle/sgt/sge`, `ult/ule/ugt/uge`; source bool equality and char ordering use dedicated opcodes below |
| FP arithmetic | `fadd`, `fsub`, `fmul`, `fdiv`, `fneg` | f32/f64 | Strict IEEE default; no fast-math flags |
| FP compare | `fcmp` | bool / predicate + same-width FP operands | Predicates `oeq`, `une`, `olt`, `ole`, `ogt`, `oge`, `ord`, `uno`; `une` implements source `!=` and is true for unordered NaN operands |
| Casts | `sext`, `zext`, `trunc`, `sitofp`, `uitofp`, `fpext`, `fptrunc`, `fptosi.checked`, `fptoui.checked`, `int_to_char.checked`, `char_to_int` | typed result; checked forms also yield validity flag | Exact width, rounding and trap rules from Language Spec |
| Selection | `select` | result T / bool + T + T | Pure, no implicit control-flow side effects |
| Aggregate | `aggregate.make`, `aggregate.copy`, `aggregate.move`, `enum.make`, `extractvalue`, `insertvalue`, `enum.tag`, `enum.payload` | typed aggregate/field/tag/payload | Must preserve declared layout; `enum.payload` requires a dominating matching variant proof or verifier-checked proof token |
| Address | `stack.addr`, `global.addr`, `fn.addr`, `field.addr`, `element.addr`, `slice.element.addr`, `ptr.offset.unsafe` | typed pointer | Array/slice element address requires a dominating bounds proof; raw pointer offset is unsafe |
| Fat references and slices | `fatref.make`, `fatref.load`, `fatref.store`, `fatref.data`, `fatref.length`, `slice.from.array`, `string.literal` | logical `FatRefValue` or component | Preserve paired pointer/length semantics, mutability and `CarrierId`; details below |
| Memory | `load`, `store`, `memcpy`, `memmove`, `memset` | typed value / pointer operands | Explicit alignment, type, alias/provenance and memory effect; `memcpy` requires non-overlap, `memmove` permits overlap |
| Storage lifetime | `lifetime.start`, `lifetime.end` | no result | Optimization hint only; cannot change observable reads/writes or destruction |
| Calls | `call.direct`, `call.indirect` | zero or one result per returning source function signature | Explicit calling convention, argument types, effects and may-trap metadata; never-returning calls use terminators below |
| SSA merge | `phi` | typed value / edge-indexed incoming values | One incoming value per predecessor edge, all same type; first in block |
| Debug | `dbg.value`, `dbg.declare`, source location | metadata | Non-semantic; must not affect runtime behavior |

`unit` has no SSA value or machine operand, including when used as an enum payload. Other zero-sized aggregates are address-only and have no data moves/loads/stores, but may still have initialization and drop effects (including a zero-sized type with a user `Drop` implementation). `bool.not`/`bool.eq`/`bool.ne` implement boolean operations; integer `not` is bitwise complement. `char.icmp` is comparison of Unicode scalar values. `ptr.eq`/`ptr.ne` compare same-typed raw pointers. `ref.to.raw` and `ptr.qualify` implement only safe conversions; all other pointer reinterpretations require explicit unsafe opcodes/effects. A `never` expression terminates the block via `trap`/non-returning call or control-flow terminator; no normal `never` value may be manufactured.

### 3.1 Normative opcode signatures

Notation: `T_int` is any fixed-width integer; `T_s`/`T_u` are signed/unsigned integers; `T_fp` is `f32` or `f64`; `ptr<T, q>` is a typed raw pointer with qualifier `q`; `usize` is u64 on this target. A checked operation returns `(value, valid_bool)`; the value is a deterministic low-width bit pattern but is semantically usable only on a control-flow path where the validity flag is true. The lowering must branch to the specified runtime trap when the valid flag is false before executing any target instruction that could itself fault or produce an invalid architectural result; the verifier checks that invalid results cannot reach observable uses. `unit` produces no SSA value.

| Opcode | Signature |
|---|---|
| `iconst` | immediate bit pattern + integer type → `T_int` |
| `fconst` | exact IEEE bit pattern + `T_fp` → `T_fp` |
| `bconst`, `charconst`, `nullconst` | typed literal payload → `bool`, `char`, or nullable `ptr<T,q>` |
| `iadd.checked`, `isub.checked`, `imul.checked` | `T_s × T_s → (T_s, bool)` |
| `uadd.checked`, `usub.checked`, `umul.checked` | `T_u × T_u → (T_u, bool)` |
| `ineg.checked` | `T_s → (T_s, bool)` |
| `iadd.wrap`, `isub.wrap`, `imul.wrap` | `T_s × T_s → T_s` |
| `uadd.wrap`, `usub.wrap`, `umul.wrap` | `T_u × T_u → T_u` |
| `ineg.wrap` | `T_s → T_s` |
| `uneg.wrap` | `T_u → T_u` |
| `sdiv.checked`, `srem.checked` | `T_s × T_s → (T_s, bool)`; invalid for divisor zero or signed minimum / -1 |
| `udiv.checked`, `urem.checked` | `T_u × T_u → (T_u, bool)`; invalid for divisor zero |
| `and`, `or`, `xor`, `not` | integer operands of identical type → same integer type |
| `bool.not` | `bool → bool` |
| `bool.eq`, `bool.ne` | `bool × bool → bool` |
| `icmp` | integer `T × T` + signed/unsigned predicate → `bool` |
| `char.icmp` | `char × char` + `eq/ne/ult/ule/ugt/uge` → `bool` |
| `fcmp` | `T_fp × T_fp` + defined FP predicate → `bool` |
| `ptr.eq`, `ptr.ne` | identical `ptr<T,q> × ptr<T,q> → bool` |
| `shl.checked_count`, `ashr.checked_count`, `lshr.checked_count` | `T_int × u32 → (T_int, bool)`; invalid when count >= bit width |
| `sext`, `zext`, `trunc` | integer source → integer destination with specified extension/truncation |
| `sitofp`, `uitofp` | integer source → `T_fp` |
| `fpext`, `fptrunc` | `T_fp` → `T_fp` |
| `fptosi.checked`, `fptoui.checked` | `T_fp → (T_int, bool)` |
| `int_to_char.checked`, `char_to_int` | integer → `(char,bool)`; `char → u32` |
| `ref.to.raw` | For a sized v1 data type `T`, `&T → *const T`; `&mut T → *mut T` or `*const T`; rejects unsized `str`/`[T]` references; preserves the source loan metadata and does not extend its region |
| `ptr.qualify` | `*mut T → *const T` with identical sized `T`; safe qualifier weakening only |
| `ptr.reinterpret.unsafe` | raw `ptr<T,q> → ptr<U,q2>` where `T`/`U` are sized v1 pointees or `unit`; preserves address bits but yields no validity/provenance proof; unsafe effect |
| `ptr.to.int.unsafe`, `int.to.ptr.unsafe` | raw pointer ↔ `usize` only; preserves the 64-bit address bits but not a dereference-validity or provenance guarantee; unsafe effect |
| `select` | `bool × T × T → T` |
| `aggregate.make` | destination pointer + aggregate type + ordered field/element operands matching layout → no result; `WriteMemory` |
| `aggregate.copy` | fresh destination pointer + source aggregate pointer + aggregate type → no result; `ReadMemory | WriteMemory`; source must be Copy and regions must not overlap |
| `aggregate.move` | fresh destination pointer + source aggregate pointer + aggregate type → no result; `ReadMemory | WriteMemory`; ownership transfers and source drop state is cleared in preceding MIR/drop metadata |
| `extractvalue` | aggregate pointer + constant field/index path → scalar field value or pointer to aggregate subobject; `ReadMemory` for scalar field |
| `insertvalue` | uniquely owned destination aggregate pointer + constant field/index path + matching field value/source pointer → no result; `WriteMemory` |
| `enum.make` | destination enum pointer + enum type + variant ID + optional matching payload → no result; `WriteMemory` |
| `enum.tag` | enum pointer → u32 discriminant; `ReadMemory` |
| `enum.payload` | enum pointer + dominating variant proof → pointer to non-unit declared payload; unit payload produces no value/address |
| `stack.addr`, `global.addr` | frame object or immutable global/string symbol → typed pointer |
| `fn.addr` | internal function symbol + exact function-pointer type → non-null function pointer value; relocation/linkage recorded |
| `field.addr` | pointer-to-struct + field ID → pointer-to-field type |
| `element.addr` | pointer-to-fixed-array + exact `ValueId<usize>` index + matching `BoundsProofId` → `ptr<T,q>` element pointer |
| `slice.element.addr` | `FatRefValue` + exact `ValueId<usize>` index + matching `BoundsProofId` → `ptr<T,q>` element pointer; `q=const` for `&[T]`, `q=mut` for `&mut [T]`; result preserves carrier provenance |
| `fatref.make` | non-null typed `ptr<T,q>` data pointer + `ValueId<usize>` length + slice/string kind + mutability + `CarrierId`/`RegionId`/loan-set metadata → logical `FatRefValue`; `q=const` for shared and `q=mut` for exclusive; the verifier checks pointee type, referent layout, region and mutability agreement; no memory access |
| `fatref.load` | typed pointer to initialized 16-byte fat-reference descriptor + 8-byte alignment + valid descriptor-slot metadata → paired data pointer/length `FatRefValue` for the carrier recorded in that slot; `ReadMemory`; never exposes the components independently. If source semantics require a shared-reference copy, MIR assigns a fresh destination carrier and `fatref.store` uses copy mode |
| `fatref.store` | typed pointer to 16-byte fat-reference descriptor + matching `FatRefValue` + 8-byte alignment + explicit copy/move transfer mode → no result; writes data pointer at offset 0 and length at offset 8 and updates destination carrier metadata; `WriteMemory` |
| `fatref.data` | `FatRefValue` → typed data-pointer component; compiler-internal only, does not create a source raw pointer or extend/change the carrier region |
| `fatref.length` | `FatRefValue` → `usize` component; compiler-internal projection |

The descriptor's runtime bytes contain only the data pointer and length. For `&str`, the data pointer is `ptr<u8,const>`; for `&[T]`/`&mut [T]`, it is `ptr<T,const>`/`ptr<T,mut>`. `CarrierId`, `RegionId`, mutability and loan relationships are compiler metadata attached to typed descriptor storage and call/return bindings; they are not serialized into extra descriptor words. Every addressable fat-reference slot has a compiler-side descriptor state containing its canonical reference type, `CarrierId`, `RegionId`, possible `LoanId` set and initialization state. `fatref.store` writes the two words and atomically updates that compiler-side state; `fatref.load` reads both words and may produce a `FatRefValue` only when the current typed storage state is initialized and its metadata is known. A slot state is invalidated by any operation that could write its bytes without preserving this metadata. At CFG joins, descriptor states must be compatible in reference kind, pointee type, mutability and outlives constraints; the compiler creates one fresh merged carrier and unions the possible loan set only when the borrow checker has proved the join valid. Otherwise the program is rejected before SSA. Calls do not transmit compiler metadata as bytes: the call-site signature/ownership mapping establishes the callee parameter carrier and abstract region; return metadata is checked against the declared output region and mapped back to the caller carrier. Generic `memcpy`/`memmove`, raw byte loads/stores or unknown aliasing writes may not copy, inspect or mutate a live fat-reference descriptor unless the compiler proves the operation preserves the associated metadata; otherwise the verifier rejects it. MIR ownership decides whether the source carrier is copied (shared) or moved/reborrowed (exclusive) before lowering; the SSA store opcode itself does not create a second ownership permission. Copying a shared fat reference creates a fresh destination `CarrierId` with the same pointee, abstract region and possible loan set; the source carrier remains live. Loading a descriptor for an ordinary use recovers the carrier recorded for that slot; a source-level shared copy is represented explicitly by a fresh destination carrier and copy-mode store. Moving an exclusive fat reference transfers its carrier/loan identity and invalidates the source slot. A reborrow creates a child loan and a fresh carrier linked to its parent. `aggregate.make`/`aggregate.move` for compiler-generated closure environments apply the same rules recursively to captured reference fields.
| `slice.from.array` | pointer to `[T; N]` place + compile-time `N` + borrow mutability/`CarrierId`/`RegionId`/loan-set metadata → `FatRefValue` with `ptr<T,q>` to the first element (or the aligned array-place address token when `N == 0`) and `usize` length `N` |
| `string.literal` | immutable `.rodata` symbol + UTF-8 byte length → shared `FatRefValue` of type `&'static str`, with data component `ptr<u8,const>`; no NUL terminator |
| `ptr.offset.unsafe` | raw pointer + isize element count → same-pointee raw pointer; unsafe effect |
| `load` | pointer to scalar/thin-reference/function-pointer + alignment + alias metadata → pointee value; `ReadMemory` |
| `store` | pointer to scalar/thin-reference/function-pointer + matching value + alignment + alias metadata → no result; `WriteMemory` |
| `memcpy`, `memmove` | dst pointer + src pointer + byte count `usize` + alignment; no result |
| `memset` | dst pointer + byte value + byte count `usize`; no result |
| `lifetime.start`, `lifetime.end` | frame/global object ID → no result; non-semantic hint |
| `call.direct`, `call.indirect` | callee/signature + exactly typed arguments (including indivisible `FatRefValue` bundles) → zero or one result for a returning function; aggregate and fat-reference results are written through hidden `sret` storage |
| `phi` | one `(predecessor edge, value)` pair per incoming edge → one scalar value of common type; a fat-reference phi is a verifier-linked pair of data-pointer and length phis with identical edges and one shared, freshly merged `CarrierId`/`RegionId` plus the borrow-checker-approved union of possible `LoanId`s |
| `dbg.value`, `dbg.declare` | value/place + source metadata → no runtime result |

Function parameters are entry-block definitions with stable source parameter indices and optional lowered indices; they are not emitted as ordinary instructions. A source-level `unit` parameter remains a typed source binding whose value is the unique `()` value, but it has no `ValueId`, is erased from the private machine signature and consumes no ABI slot. Aggregate parameters/results are represented by pointers to address-only objects and lower through the private ABI pointers, never through aggregate machine registers. Fat references are the exception to scalar-only `load`/`store`: `fatref.load`/`fatref.store` move the pair as one logical reference descriptor. A fat reference passed by value is materialized into a 16-byte descriptor object and passed indirectly under the private language ABI; a fat-reference result is written through hidden `sret` storage. Aggregates cannot be loaded/stored as ordinary SSA values; use aggregate operations or explicit `memcpy`/`memmove` where ownership and overlap rules permit. Checked arithmetic, checked casts and bounds checks must expose their validity flag/proof until a trap branch consumes it. The IR has no `unitconst`, no generic `bitcast`, no poison/undef and no implicit integer/pointer conversion. `global.addr` addresses only immutable compiler-known constant data and string-literal data in v1. `fn.addr` is the only operation that materializes an internal function address as a first-class function-pointer value.

### 3.1.1 Division and shift guard lowering

- `sdiv.checked`/`srem.checked` are valid only when the divisor is nonzero and the pair is not signed-minimum divided/remaindered by `-1`. `udiv.checked`/`urem.checked` are valid only when the divisor is nonzero. The backend must test these conditions and branch to the matching trap path before issuing `idiv`/`div`; it must never rely on the CPU divide exception as the language guard.
- Shift-count checks compare the full `u32` count against the left operand bit width before moving it into CL or any narrower register. A count that would be masked by x86 hardware remains invalid according to language semantics.
- `shl.checked_count` checks only the count; shifted-out bits are discarded and do not cause overflow.

### 3.2 Function values and closure lowering

- A named internal function item becomes a first-class function pointer only through the explicit source cast defined in Language Spec §10.4; lowering emits `fn.addr` with the exact monomorphic signature and matching safety qualifier.
- A closure has a compiler-generated concrete aggregate type containing its code pointer and capture environment. The environment fields follow capture-list order. A closure construction uses `fn.addr` plus `aggregate.make` into a closure object address; captures are copied, borrowed or moved according to the resolved capture mode.
- A closure call extracts the code pointer and passes a pointer to the closure environment as a hidden argument to `call.indirect`. If the closure returns an aggregate, the hidden `sret` pointer is first, the environment pointer second, and explicit parameters follow. Closure aggregate storage is address-only; capture-field accesses use `field.addr` and ordinary loads/stores. `FnOnce` calls transfer ownership of the closure object to the callee and clear the caller's drop state before the call; the callee drops the environment on normal return unless ownership of a capture was moved onward. `Fn`/`FnMut` calls borrow it for the call duration. `Fn` uses a shared environment borrow, `FnMut` a unique environment borrow. The generated closure body receives the hidden environment pointer and addresses capture fields through it.
- A closure's generated type may be passed as a monomorphized generic argument under a matching callable bound. It may not be stored in an aggregate/collection or returned in v1. The verifier checks the hidden environment parameter and call capability. `FnOnce` ownership transfer is represented in MIR/drop flags and must be complete before SSA; the SSA/ABI call itself does not invent or duplicate ownership.

### 3.3 Checked-result validity protocol

Every value-producing checked opcode yields a value tagged with a unique `GuardId` and a `valid_bool` result. Proof-only guards such as `bounds.check` produce only `valid_bool` plus a `GuardId`; their proof token is minted on the success edge and is not a runtime value. For `bounds.check`, the verifier-only base-provenance token is paired with the exact SSA index and length operands. `valid_bool` is true exactly when the source operation is defined and representable. The only legal consumption protocol is:

```text
(value, valid) = checked_op(...)
cond_br(valid, .ok, .invalid)
.ok:       use(value) ...
.invalid:  trap(kind_for_checked_op)  // e.g. Overflow, DivisionByZero, InvalidChar, Bounds
```

The invalid successor must terminate in `trap` or a verified non-returning runtime trap call and may not have a successor. A proof-only bounds guard does not produce a numeric operation value; its matching success edge carries a `BoundsProofId` required by `element.addr` or `slice.element.addr`. The proof is a verifier capability, not a first-class runtime SSA value. `GuardKind` is one of `Overflow`, `DivisionByZero`, `DivisionOverflow`, `InvalidCast`, `InvalidShift`, `InvalidChar`, or `Bounds`; the trap reason must match the originating opcode and source operation. The schematic example below is illustrative: the trap kind is selected from the opcode's declared guard contract, not limited to the three examples shown. The verifier associates a value-producing result with its `GuardId`, or for a proof-only guard creates a `BoundsProofId` capability on the true edge of the matching branch. It proves that edge dominates every guarded address use and rejects uses on the false edge or at joins that do not preserve the proof. For bounds checks, the proof is tied to the exact base-provenance token and exact index/length SSA operands; substituting another index, base or length invalidates it. The token is verifier metadata identifying the array place or fat-reference carrier, not an untrusted runtime integer or a source-visible pointer. The base-provenance token is not lowered as a machine operand and does not require a runtime comparison; machine code compares the index and length, while the compiler verifier enforces proof identity. `valid_bool` may be used only by the guard branch and debug metadata. This prevents any fallback low-width bit pattern from escaping after failure.

## 4. Terminators and CFG rules

Required terminators:

- `br(target)`
- `cond_br(condition, true_target, false_target)`
- `switch(value, cases, default_target)`
- `ret(optional_value)`
- `trap(kind, optional_message)`
- `call.noreturn.direct(callee, signature, args)` / `call.noreturn.indirect(target, signature, args)`

`call.direct` and `call.indirect` are ordinary instructions and must have a normal continuation. Each call record contains an exact monomorphic signature, explicit source arguments in source order, calling convention, effects, optional `sret_dest` for aggregate results and optional `environment_pointer` for closure calls. The IR keeps these hidden operands separate; backend lowering orders them as `sret_dest`, closure environment pointer, then non-unit explicit parameters. A call whose callee returns `never` is represented by a `call.noreturn.*` terminator with no successors and no result destination. `ret` carries no operand for `unit` or aggregate results (aggregate results have already been written to hidden `sret` storage); it carries one scalar/pointer/function-pointer value for other returning types. A `never` function cannot contain a reachable `ret`. There is no source-visible exception/unwind edge.

CFG rules:

1. Every block has exactly one terminator and no instruction follows it.
2. Predecessor/successor relations are symmetric.
3. Duplicate successor edges are canonicalized before SSA construction; if a transformation preserves parallel edges, each edge has a stable identity and phi inputs are edge-indexed.
4. Each phi is first in its block and has exactly one incoming value per predecessor edge. Aggregate/address-only and `unit` types are illegal phi result types; lower aggregate joins through a common destination object initialized on each incoming edge.
5. Every phi input has the phi's type and its definition dominates that incoming edge. Scalar `phi` is restricted to first-class scalar, thin pointer/reference and function-pointer types; `unit`, `never` and address-only aggregates are rejected. A fat-reference merge is represented only by a paired pointer/length phi bundle: both phis have identical incoming edges and a shared `CarrierId`/`RegionId`; the data-pointer qualifier must match mutability, and mismatched lengths, pointee types, mutability or region metadata are verifier errors.
6. Ordinary uses are dominated by definitions. For unreachable components, dominator analysis adds a synthetic root edge to each component not reachable from entry; no definition in one disconnected component can dominate another.
7. Every block belongs to one function; removed blocks/values cannot leave dangling IDs.
8. Critical-edge splitting is available to transformations that require edge-local copies.

## 5. Memory and effect model

The language has a single-threaded sequential memory model in v1. No atomic/volatile ordering exists. Loads/stores through safe references are valid by language invariant; raw-pointer memory operations are admitted only from unsafe-checked HIR and carry `MayTrap` conservatively for possible hardware faults, while violating the raw-pointer preconditions is UB rather than a language-defined trap.

An instruction has a conservative effect summary over:

- `ReadMemory`
- `WriteMemory`
- `Allocate`
- `Free`
- `MayTrap`
- `NoReturn`
- `UnknownExternal`

`load`, `fatref.load` and scalar `extractvalue`/`enum.tag` read; `store`, `fatref.store`, `aggregate.make`, `aggregate.copy`, `aggregate.move`, `enum.make` and `insertvalue` write; memory intrinsics read/write as appropriate. `fatref.make`, `fatref.data`, `fatref.length`, `slice.from.array`, `string.literal` and `bounds.check` are pure except for their explicit guard/trap control-flow protocol. `extractvalue` of a unit field yields no SSA value; `extractvalue` of a zero-sized non-unit aggregate yields its address-only place token. `enum.payload` computes a proof-guarded address without loading a non-unit payload; for a unit payload it produces no SSA value or address. An ordinary load may be deleted only if its result is unused and the compiler proves it valid, non-trapping and without a required read side effect; otherwise it remains observable to the optimizer. A call without a proven summary is `ReadMemory | WriteMemory | MayTrap | UnknownExternal`. A `call.noreturn.*` terminator additionally carries `NoReturn`; its absence of successors is verifier-checked. A call summary may be refined only by a verified compiler-known intrinsic or a user function whose body has been analyzed under whole-program visibility. Calls return either no SSA value (`unit`/`never`) or one SSA value; multiple-result instruction semantics are reserved for compiler operations such as checked arithmetic. `trap` is observable and cannot be removed or moved if that changes whether/when a program traps.

Alias analysis is conservative:

- Distinct stack objects do not alias.
- Distinct known fields of a non-union struct do not alias.
- Distinct constant indices of the same fixed array do not alias.
- Unknown pointers, dynamic indices, dereferences and foreign pointers may alias.
- Unsafe pointer provenance is not guessed. If proof is absent, assume aliasing.

MemorySSA is a Tier B enhancement, not a precondition for the first correct optimizer. Without MemorySSA, memory transformations must use conservative alias/effect reasoning and preserve ordering around unknown calls.

## 6. Verifier contract

The verifier must provide deterministic error codes and reject at least:

- Missing/multiple terminators or instruction-after-terminator.
- Invalid block IDs, CFG asymmetry and malformed switch edges.
- Duplicate definitions, undefined values and type mismatch.
- Invalid phi placement, missing/extra edge inputs or wrong edge dominance.
- Ordinary use not dominated by its definition.
- Invalid operand counts/types/predicates.
- Invalid checked-operation result/valid-flag pairing or use without a dominating success-edge guard.
- Invalid aggregate copy/move source-destination overlap or ownership metadata.
- Invalid call sret/environment metadata or source-to-lowered parameter mapping.
- Invalid pointer element type, alignment or proof metadata.
- Fat-reference bundle mismatch: component type/length mismatch, absent paired phi, inconsistent incoming edges, carrier/region/mutability mismatch, incompatible descriptor-slot metadata at a join, uninitialized/unknown descriptor metadata at `fatref.load`, generic byte-copy of a live descriptor, mismatched call/return region mapping, or `element.addr`/`slice.element.addr` lacking a dominating `BoundsProofId` tied to the exact base/index/length operands.
- Incorrect memory effect declaration for a built-in opcode.
- Illegal call signature/calling convention.
- Non-returning value use or invalid `never` control flow.
- Invalid source/debug metadata references.

Run verification after each pass in debug/test builds and at every backend boundary in all builds. Verifier failure is an internal compiler error, never a recoverable source error.

## 7. Analyses

### Mandatory

- CFG and reachability.
- Dominator tree/frontiers; post-dominators when required.
- Loop forest/natural-loop detection and preheaders.
- Liveness.
- Use-def/def-use chains.
- Side-effect summaries.
- Conservative alias analysis.
- Constant/value numbering support.

### Implement only when a pass needs them

Reaching definitions, available expressions, MemorySSA, scalar evolution, escape analysis, interprocedural summaries and profile data. Document algorithm, complexity and invalidation for each analysis.

## 8. Pass-manager contract

Each pass declares:

- Name and stable version identifier.
- Required analyses.
- Analyses preserved and invalidated.
- Whether it changes CFG, values, memory, types, effects or debug locations.
- Preconditions and postconditions.
- Semantic preservation argument.
- Unit/golden/differential tests.

The manager supports deterministic pipelines, `--dump-passes`, before/after IR dumps, per-pass timing and verifier-on-each-pass mode. Stale analysis results must never be reused.

## 9. Optimization contracts

| Pass | Preconditions | Must preserve / may invalidate |
|---|---|---|
| Constant folding | Fully typed constant operands | Exact checked/wrapping/FP semantics; may simplify instructions only |
| Instruction combining | Known opcode semantics | No reassociation unless proven legal; may invalidate value numbering |
| CFG simplification | Valid CFG | Branch and phi semantics; invalidates CFG, dominance, loops, liveness |
| Unreachable block elimination | Reachability computed | Remove only blocks unreachable from entry; updates phi edge sets and analyses |
| SCCP | Valid SSA and executable-edge lattice | May replace values/branches; must preserve traps and strict FP |
| DCE | Use-def and side-effect metadata | Remove only unused pure non-trapping instructions; preserves `MayTrap`/effects |
| ADCE | Control dependence/post-dominance as needed | Same as DCE, including observable control dependence |
| GVN/CSE | Dominance and value-numberable pure ops | Only merge semantically identical operations; memory CSE requires alias proof |
| Stack-slot promotion | Non-escaping slot; memory-use restrictions proven | Preserve lifetime and address observability; may alter CFG/SSA |
| SROA | Aggregate layout and uses known | No field reordering; preserve initialization/drop semantics already elaborated |
| Redundant load/store elimination | Alias/effect proof | Must preserve unknown call and pointer alias behavior |
| LICM | Natural loop/preheader; loop invariance proven | Do not hoist trapping ops unless execution is guaranteed; preserve memory effects |
| Strength reduction | Induction/range proof | Preserve checked overflow, shift traps and exact integer widths |
| IV simplification | Canonical loop and range proof | No changed termination or overflow behavior |
| Inlining | Body available, recursion/code-growth budget | Preserve evaluation order, traps, ownership/drop behavior, calling semantics and debug mapping |
| Tail-call optimization | ABI-compatible tail position and no pending cleanup | Preserve stack/ABI and destruction semantics |
| Escape analysis | Proven allocation lifetime and alias constraints | Stack allocation only when no escape/use-after-scope is possible |

Optimization pipeline names and ordering are versioned:

- `O0`: verifier, required lowering/canonicalization only; prioritize debuggability.
- `Og`: debug-friendly canonicalization with limited transformations.
- `O1`: constant folding, instruction combining, CFG cleanup, SCCP, DCE, basic GVN and eligible stack-slot promotion.
- `O2`: O1 plus ADCE, stronger GVN/CSE, SROA, loop passes, budgeted inlining and conservative memory optimization.

No fast-math mode is part of v1. O2 may not change source-visible checked arithmetic or FP behavior.

### 9.1 Mandatory optimizer algorithm contracts

The named passes use these v1 baseline algorithms. Replacements require a written semantic-equivalence argument and the same tests.

- **Constant folding:** evaluate typed constants with exact language integer/FP rules. Checked operations fold only to a valid result or a false-validity result that retains its mandatory trap path.
- **Instruction combining:** apply local type/opcode-aware rewrite rules. No reassociation, distributive expansion, FMA contraction, NaN assumption or signed-zero elimination under strict semantics.
- **CFG simplification:** fold proven constant branches, remove only unreachable blocks, merge eligible blocks and repair edge-indexed phi inputs; preserve trap paths and debug attribution.
- **SCCP:** use `Unknown`, `Constant(c)`, `Overdefined` value states and executable-edge tracking. Do not discard a possible trap edge without proof.
- **DCE:** root terminators, traps, may-trap instructions, observable writes, unknown calls, allocation/free effects and non-returning effects; walk def-use backwards and delete only dead pure instructions.
- **ADCE:** extend DCE with control-dependence marking from post-dominators; remove branch/control only when no observable value, effect, trap or termination behavior changes.
- **GVN/CSE:** key by opcode, type, operands, flags and dominance context. Memory reads require alias/effect proof and are not merged by basic GVN. Unknown calls/writes invalidate relevant memory facts.
- **Stack-slot promotion:** promote only non-escaping scalar slots with direct loads/stores, no address escape and no observable address identity. Insert phis via dominance frontiers and rename along the dominator tree.
- **SROA:** split aggregates only when layout and all uses are known; preserve initialization, aliasing, address observability and destructor order.
- **LICM:** hoist invariant operations only when safe on every path that enters the loop; never speculate a possibly trapping operation out of a conditional path. Loads require a no-alias/no-write proof.
- **Induction-variable simplification/strength reduction:** require canonical induction/range proof and preserve checked overflow, shift traps and loop termination exactly.
- **Inlining:** require monomorphic body and obey deterministic code-growth budgets; preserve argument evaluation order, drop/borrow, trap order, ABI and source locations.
- **Tail calls:** only in ABI-identical tail position without pending drops, loans, local storage lifetime, sret alias hazards or unfulfilled callee-save obligations.

Every pass requires unit tests for every rewrite family, negative tests for blocked preconditions, pass verifier checks, randomized differential tests and before/after measurements. No pass enters a release pipeline until all are satisfied.

## 10. SSA construction and destruction

- SSA construction uses dominance-frontier placement for phi nodes and renaming over the dominator tree; it must handle loops and irreducible CFG admitted by the IR.
- The verifier independently checks the resulting SSA.
- SSA destruction inserts edge-specific parallel copies. Critical edges are split when necessary. Cycles are resolved with a temporary virtual register or spill slot.
- Machine IR may remain virtual-register SSA until phi elimination / register-allocation preparation. After two-address legalization or physical assignment it may be non-SSA; the verifier changes accordingly.

## 11. LLVM lowering contract

- LLVM lowering consumes only verified project SSA IR.
- Checked arithmetic lowers to explicit overflow detection and a defined trap path. Do not emit LLVM `nsw`/`nuw` unless the condition is proven.
- Do not emit fast-math flags under default semantics.
- Do not emit LLVM `inbounds` GEP unless source-language object bounds/provenance preconditions are established.
- Calls, memory effects, strict FP and trap edges must be represented conservatively.
- Pin the LLVM release. Disable LLVM optimization or control it separately when measuring the custom optimizer; label LLVM-optimized comparisons distinctly.

## 12. IR evaluator and serialization

A reference interpreter over typed HIR is mandatory. An SSA interpreter is strongly recommended for pass-level differential validation. Both share language semantics and must reject unsupported unsafe/FFI operations rather than approximate them.

Provide deterministic textual dumps for HIR/MIR/SSA/Machine IR, stable IDs, source locations, phi inputs and CFG DOT export. These are debugging interfaces, not stable binary formats.

## 13. IR conformance suite

Include fixtures for every opcode family, each terminator, phi through loops/critical edges/irreducible CFG, invalid verifier states, checked overflow, wrapping arithmetic, signed/unsigned division traps, shift boundaries, NaN comparisons, pointer alias cases, unknown calls, drop calls, pass invalidation, optimized-vs-unoptimized behavior and LLVM-vs-native differential execution. Add fat-reference construction/load/store/pair-phi tests, `&[T; N]` and `&mut [T; N]` unsizing tests, immutable string-literal `.rodata` tests, bounds-check dominance tests, slice element mutation/borrow tests, descriptor call/return lowering tests and negative tests proving fat references cannot be split, mis-typed or passed through the C ABI.

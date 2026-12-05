# Ownership, Move Analysis and Borrow Checker Specification v2.1

**Status:** Normative implementation contract for the language v1.0 supported subset.  
**Runs on:** MIR, after type checking and generic monomorphization, before final drop elaboration and SSA lowering.

This specification deliberately defines a smaller system than Rust's borrow checker. It must be implemented exactly as documented and must reject unsupported patterns rather than silently approximating them.

---

## 1. Required pipeline

```text
Typed HIR
  -> monomorphize reachable generic instances
  -> lower to ownership-aware MIR
  -> definite-initialization / move analysis
  -> reference and loan data-flow (NLL)
  -> borrow and lifetime validation
  -> drop elaboration
  -> typed SSA IR
```

The checker operates on typed MIR. It must not infer borrow safety from AST lexical scopes alone.

## 2. MIR place model

A `Place` is:

```text
Place {
  root: LocalId | GlobalId | StaticId,
  projections: [Projection]
}

Projection =
    Field(FieldId)
  | ConstantIndex(uint64)
  | DynamicIndex(ValueId)
  | DerefSharedRef
  | DerefMutableRef
  | DerefRawPointer
```

MIR must distinguish a value read from a place read, a move from a copy, and a borrow from a raw address operation. A fat reference is one logical reference carrier represented by a data-pointer component and a length component; both components share one `CarrierId`, `LoanId` set and region, and neither component may be independently moved, returned or stored.

Required MIR operations include:

- `StorageLive(local)`, `StorageDead(local)`.
- `Assign(place, operand)`.
- `Use(place)` / `Copy(place)` / `Move(place)`.
- `BorrowShared(result, place)` / `BorrowMutable(result, place)`; when the expected type is a slice reference and the place is a fixed array, the operation also records the array-to-slice unsizing coercion and array length.
- `ReborrowShared` / `ReborrowMutable`.
- `Call`, `Switch`, `Goto`, `Return`, `Panic`.
- `Drop(place)` and `DropIfInitialized(place, flag)` after elaboration.

Every MIR statement and terminator carries a source span and a stable program-point ID. The CFG has explicit predecessor/successor edges.

## 3. Mutability and initialization

### 3.1 Binding rules

- `let` creates an immutable binding. Its value may be moved, but the binding cannot be assigned again.
- `var` creates a mutable binding and may be assigned again.
- A field is mutable only when its root binding is mutable or access is through a valid `&mut` reference/raw pointer in `unsafe`.
- Assignment is permitted only to a mutable place.
- No uninitialized local declarations exist in source syntax; every local has an initializer.

### 3.2 Definite initialization data-flow

Track a **set of possible states** for each whole local, not one lossy `MaybeInitialized` state:

```text
InitAtom  = U | I | M        // Uninitialized | Initialized | Moved
InitState = non-empty subset of {U, I, M}
Entry(StorageLive) = {U}
Join(a, b) = a union b
```

The seven non-empty states form a finite powerset lattice. A local is definitely initialized only when its state is exactly `{I}`.

Transfer rules:

- `StorageLive(local)` sets `{U}`.
- At function entry, every source parameter local is `{I}`. An owned parameter whose type has `needs_drop(T)` starts with its drop flag true; scalar/reference parameters without drop glue have no flag. `GlobalId` and `StaticId` are MIR roots for immutable constant-item storage and string-literal storage. Language v1 has no user-declared `static` or mutable global variables. Constant items are initialized before program entry and are not mutable through safe source operations. Function/linker symbols are represented by symbol operands, not by `Place` roots.
- Successful whole-local initialization/assignment sets `{I}`. For mutable reassignment, conditionally drop the old value first when its runtime drop flag is true.
- A whole-value move is legal only from `{I}` and sets `{M}`.
- `Copy`, read, borrow, by-reference call use and ordinary drop are legal only from `{I}`.
- `StorageDead(local)` is legal only after required drops and when no safe loan of the local remains live; it removes the local from the data-flow domain.
- CFG joins use set union. A deterministic worklist computes the least fixed point, including loop backedges.
- Any state containing `U` reports `E0401` (uninitialized/maybe-initialized); a state containing `M` but not `U` reports `E0402` (use-after-move). Mixed states include predecessor labels describing the possible states. This precedence makes the diagnostic code deterministic for `{U,M}`.
- A mutable local with a mixed state may be overwritten without reading the old value. A `let` binding cannot be assigned after initialization or move.

This is a forward fixed point over explicit MIR CFG edges. It does not use symbolic path-condition solving. Runtime drop flags preserve path-specific initialization at joins.

## 4. Move semantics

- Non-`Copy` operands are moved when used by value, passed by value, returned or assigned.
- `Copy` operands are copied.
- Whole-value moves only from ordinary places. Partial moves from struct/tuple/array projections and direct enum-place projections are rejected. The sole exception is moving the complete active enum payload into a `Variant(binding)` match binding when the enum has no user-defined `Drop`, as defined in §4.2; this transfers one whole payload value rather than exposing a partially moved source place.
- A type implementing `Drop` cannot implement `Copy` and cannot be partially moved or destructured to extract a payload. Its built-in `drop(&mut self)` implementation is compiler-invoked only; direct method calls are rejected. The body may mutate fields but cannot move fields out of `self`; ordinary borrow checking enforces this.
- Moving from a `let` makes it unavailable permanently. Moving from a `var` permits later whole-value reinitialization.
- Moving a value transfers responsibility for its eventual destruction; the moved-from place is not dropped.
- A borrow/move or mutable access/move conflict is rejected when the relevant loan is live.

### 4.1 Move analysis at joins

The powerset state preserves all possible predecessor states. `{I,M}` means initialized on some paths and moved on others; `{I,U}` means initialized on some paths and never initialized on others. Both reject reads but produce different diagnostics. A whole-value assignment to a mutable local resets the state to `{I}` after any required conditional drop. The fixed point must be tested across loop backedges.

### 4.2 Match payload ownership transfer

A match scrutinee is first materialized in an arm-scoped temporary whose logical drop state begins initialized. Pattern bindings are arm-local and are destroyed in reverse binding-creation order before a retained scrutinee temporary is destroyed. Variant tests do not move payloads. For `Variant(binding)`, copy the payload when its concrete payload type is `Copy`; otherwise move the complete payload into the binding only when the enum has no user-defined `Drop`. When a non-`Copy` payload is moved, mark the temporary's active payload as transferred, clear the temporary's logical drop flag before the transfer completes, and set the binding's drop state after successful initialization; the temporary's generated active-payload drop is suppressed. The binding owns and drops the payload. For `Variant(_)`, keep the complete temporary initialized and drop it after the arm expression when `needs_drop` is true. A zero-sized `unit` payload binding creates no storage and does not transfer ownership; the temporary remains responsible for destruction. An enum with user `Drop` permits only non-extracting patterns (`Variant` for a unit variant and `Variant(_)` for a payload variant); after the arm expression its user destructor runs first, then the active payload drop glue runs exactly once. The compiler must not mark such a complete value moved merely because its discriminant was tested. This is the sole payload-transfer exception to the no-partial-move rule; it does not apply to a closure environment or to ordinary projections.

### 4.3 Drop flags and closure-environment field state

For ordinary source locals, arbitrary partial moves are prohibited (with the whole active-payload match transfer handled as a complete ownership transfer of the scrutinee temporary). MIR defines exactly one logical drop flag for every local whose concrete type has `needs_drop(T)`. This is a semantic invariant, not a requirement that every flag survive optimization as a memory-resident boolean: the compiler may constant-fold or eliminate a flag only after proving its value at every reachable use and destruction site. Initialize it false at `StorageLive`; set it true only after successful complete initialization; clear it when ownership moves out or destruction begins; test it before conditional destruction. A whole-value assignment evaluates the RHS first, conditionally destroys the old value when the flag is true, installs the new value, then sets the flag true. At joins and loop headers, path-dependent states are represented by a runtime boolean/SSA value or equivalent control-flow predicate, never by an unsound compile-time `MaybeInitialized` guess. Function parameters with `needs_drop(T)` enter initialized with their flag true.

Compiler-generated closure environments are the sole field-level exception to the one-flag-per-source-local rule. The environment has one outer ownership state plus one internal initialized/moved state for each non-`Copy` capture field. Each capture field with `needs_drop` also has its own logical drop flag. These internal states are required because an `FnOnce` body may move one or more non-`Copy` captures while the remaining captures still require destruction. They are not user-visible partial moves and do not enable partial moves from ordinary source structs, tuples, arrays or enums. Initialize all capture states after closure construction; clear a field state before transferring that capture out; on normal `FnOnce` completion, drop every still-initialized `needs_drop` capture in reverse capture order. The caller clears the outer closure-local flag before transferring the environment to the callee; the callee owns the per-capture states. On `Fn`/`FnMut` calls the environment is borrowed and no capture may be moved out. Physical field flags may be eliminated only with path-sensitive proof.

## 5. Borrow model

### 5.1 Borrow kinds

- Shared loan: created by `&place`; multiple shared loans may coexist.
- Mutable loan: created by `&mut place`; it is exclusive against all overlapping shared/mutable loans and conflicting writes/moves.
- Raw pointer operations are unsafe and outside the static alias guarantee. The unsafe programmer must uphold active safe-loan rules: a raw-pointer write conflicting with a live shared loan or an exclusive loan is undefined behavior. Safe-reference checks are not disabled merely because a raw pointer exists.

### 5.2 Loan record

Each loan has:

```text
Loan {
  LoanId id;
  Place borrowed_place;
  BorrowKind kind;              // Shared | Mutable
  ProgramPoint origin;
  RegionId region;
  optional<LoanId> parent;      // reborrow parent
  SourceSpan origin_span;
}
```

A standalone reference value carries a set of possible `LoanId`s in compiler analysis metadata. Copying/assigning a reference propagates that set; CFG joins union incoming sets. Compiler-generated closure-capture fields may carry the same metadata. When a captured fat reference is stored in a closure environment, its descriptor words and compiler-side carrier metadata are initialized or transferred together; an environment move cannot be implemented as an untracked byte copy. Source structs, enums, tuples and arrays cannot contain references in v1, as required by Language Spec §8.3. This metadata is not a runtime value. MIR reference uses distinguish direct value use, dereference read, dereference write, call argument, reborrow and return.

### 5.3 Place overlap

Two places overlap if they may designate the same storage:

1. Different roots are disjoint unless a projection dereferences an unknown pointer/reference whose provenance analysis cannot distinguish them.
2. Same root and same field projection continue comparison.
3. Different fields of the same struct are disjoint.
4. Different constant indices of the same array are disjoint.
5. A dynamic index overlaps every index of that array.
6. A dereference projection is conservatively overlapping with another dereference from the same underlying pointer/reference value; unknown raw-pointer dereferences are treated as potentially aliasing all escaped memory.
7. If the checker cannot prove disjointness, it must assume overlap.

The checker may refine these rules only when the refinement is backed by a sound, tested provenance/alias fact.

### 5.4 Conflict rules

At a program point where loan L is live:

- Shared/shared overlap is allowed.
- Any overlapping pair involving a mutable loan is rejected unless the newer loan is a valid reborrow child that suspends its parent as described below.
- A write, move, mutable borrow or drop of a place conflicts with every overlapping live loan.
- Reading through a shared reference is allowed while shared loans are live.
- Reading through a mutable reference is allowed while its mutable loan is active and not suspended by a child reborrow.
- An ordinary direct read of a place with a live mutable loan is rejected; the read must go through the active mutable reference.

### 5.5 Reborrowing

- `&*r` from a shared reference creates a shared child loan.
- `&*r` from a mutable reference may create a shared child loan and temporarily suspends parent mutable access.
- `&mut *r` from a mutable reference creates a mutable child loan and suspends parent access for the child's active region.
- A parent loan is not considered usable while a conflicting child loan is live.
- A parent becomes usable again after every child loan has ended.
- Reborrowing from a shared reference into `&mut` is rejected.
- Reborrow parent-child relationships must be explicit in MIR and verified.

## 6. Non-lexical lifetime (NLL) analysis

### 6.1 Program points

Every basic block has ordered points immediately before and after each statement and terminator. Edges connect the end point of a block to the start point of each successor.

### 6.2 Reference-carrier propagation and liveness

The checker computes two cooperating data-flow facts.

**Forward reference-carrier propagation** maps each reference-valued local/value to a set of possible `LoanId`s. A fat reference is one logical carrier whose data-pointer and length components are inseparable: both components carry the same `CarrierId`, loan set and region; neither may be defined, killed, copied, moved, returned or stored independently. A shared-reference copy creates a fresh destination `CarrierId` while propagating the same possible `LoanId` set and region; moving an exclusive reference transfers its carrier without duplicating it; reborrowing creates a child loan and fresh carrier. Function-call parameter and return boundaries use the signature mapping described in §7. At a call boundary the caller applies the declared signature lifetime/ownership mapping; the callee receives one fresh parameter carrier linked to the corresponding abstract input region. At return, only a carrier proven to satisfy the declared output lifetime may be transferred back to the caller. The 16-byte runtime descriptor never carries `LoanId`, `CarrierId` or `RegionId` bits.

- A borrow creates a fresh loan and maps its result carrier to `{loan}`. A fat-reference local occupies one logical 16-byte descriptor slot (data pointer at offset 0, length at offset 8) plus compiler-only `CarrierId`/`RegionId`/loan metadata; the two words are never independent MIR locals or borrow-checker carriers. Descriptor initialization, assignment, move, storage and reload are one atomic ownership event over the logical carrier; a descriptor cannot be partially initialized or reloaded from untyped bytes.
- Copy/assignment propagates the source loan set to the destination only when the source reference kind is `Copy` (shared references); exclusive references are moved or reborrowed according to the MIR operation. Overwriting one carrier kills only that carrier association, not a loan still carried elsewhere.
- A reference-valued block parameter/phi unions possible `LoanId` sets from its incoming edges. If incoming types, mutability and region constraints are compatible and outlives checks succeed, the join creates a fresh merged `CarrierId`; otherwise the join is rejected. For a fat reference the new carrier identity is attached to the pointer/length pair together.
- A call result tied by its signature to an input lifetime receives that input's loan set; a `'static` result has no local loan. Across a call boundary, descriptor bytes contain only pointer and length; the caller/callee MIR contracts map the argument/result to the corresponding compile-time carrier and signature region.
- A reborrow creates a child loan for each possible parent loan in its source carrier set and records every parent-child edge.
- This is a monotone may-analysis; joins use set union and loops use a worklist fixed point.

**Backward reference-carrier liveness** uses standard equations:

```text
LiveOut[B] = union(LiveIn[S] for S in successors(B))
LiveIn[B]  = Use[B] union (LiveOut[B] - Def[B])
```

The same equations are applied at statement-level program points. A carrier is live when it may be used before overwrite or `StorageDead`. Uses include dereference, field/index access through the reference, copy/pass, return, permitted comparison, reborrow and call argument. The loan is active where at least one live carrier's propagated set contains it, plus its origin point. A reference passed to a call is live through the call; a returned reference is live through the return terminator.

A parent loan is retained while any child loan is live even if the parent carrier is otherwise dead; the parent is marked suspended for access. Access resumes only after all child loans end. A join of distinct loan identities uses their union and therefore checks every possibly active loan conservatively.

### 6.3 Region constraints

- Each explicit lifetime parameter denotes a region variable supplied by the caller.
- Each local borrow creates an inferred region bounded by the referent's storage lifetime.
- Assigning/copying a shared reference creates a fresh destination carrier while propagating its possible loan set and region. Moving an exclusive reference transfers its carrier; reborrowing creates a child loan and fresh carrier. CFG joins create a fresh merged carrier when the incoming carrier types/regions are compatible.
- A reference returned under lifetime `'a` must derive only from a parameter/static reference whose region outlives `'a`.
- A local reference cannot be returned unless its referent is static or the signature ties it to a caller-provided input lifetime.
- At calls, actual reference arguments must outlive the callee's required parameter regions. The result reference receives the region specified by the function signature/elision rules.
- A region constraint that cannot be satisfied is a compile-time error.

The implementation may represent regions as sets of CFG program points. It must solve constraints to a least fixed point and report the source borrow plus the conflicting use/escape.

### 6.4 Required algorithm

The v1 checker uses this pass order:

1. Build explicit MIR CFG, places, reference carriers and ordered program points.
2. Solve forward initialization powerset fixed point.
3. Solve forward reference-carrier loan-set propagation (union at joins).
4. Solve backward reference-carrier liveness.
5. Solve region/outlives constraints and call-result lifetime relationships to a least fixed point.
6. Derive active loans from live carriers; retain parent loans while child loans are active and mark parents suspended.
7. Check place overlap and access conflicts at every before/after program point.
8. Check return/escape constraints and ensure no safe reference outlives its referent storage.
9. Insert/update drop flags and elaborate normal-path destruction; run the MIR verifier again.

Each MIR access records its access kind and carrier/loan identity. Dereference through the active reference is permitted; unrelated access to an exclusively borrowed place is not. If safety cannot be proven, reject the program. This algorithm does not claim Rust/Polonius equivalence.

This is a deliberately bounded NLL algorithm. It must not claim full Rust borrow-checker semantics, Polonius, stacked borrows or a formal memory model.

## 7. Calls and external boundaries

- Function signatures specify shared/mutable reference parameters and lifetime relationships.
- A call with `&mut T` requires an exclusive loan for the call's dynamic extent.
- A call with `&T` requires a shared loan for the call's dynamic extent.
- Unknown foreign calls cannot retain a safe reference beyond the call unless the language signature explicitly models a returned reference tied to an input lifetime; foreign declarations with such behavior require `unsafe` at the call site.
- Raw pointers crossing FFI are unsafe and are not tracked as safe loans.
- Calls are conservative memory effects in SSA unless a compiler-known/runtime function summary proves otherwise.

## 8. Closures

- Non-capturing closures are ordinary function values.
- `move` closures capture all referenced outer locals by value: `Copy` values are copied and non-`Copy` values are moved.
- A move closure may capture a shared reference value, but its use/region is bounded by that reference's lifetime. Capturing an `&mut T` reference is rejected in v1. It cannot be returned or stored in a user aggregate in v1 because closure types are anonymous and aggregate closure fields are unsupported.
- Borrow-capturing closures without `move` are deferred. The compiler must diagnose attempted implicit capture rather than invent a capture mode.
- Closure capture fields are ordered by first lexical use in the closure body. Closure capability is inferred from body use: `Fn` if captures are only read; `FnMut` if captured state is mutated; `FnOnce` if a non-`Copy` capture is moved out. `Fn` calls take a shared environment borrow; `FnMut` calls take an exclusive environment borrow and require the closure binding to be mutable; `FnOnce` consumes the closure and is callable at most once. A non-`move` closure that refers to an outer local is rejected. Capturing `&mut T` is rejected; capturing `&T` is permitted only while its original region remains valid. The compiler encodes and verifies the inferred callable capability.
- A compiler-generated closure environment has no user destructor and cannot implement user `Drop`. Its generated drop glue destroys still-initialized capture fields in reverse capture order. For an `FnOnce` call, ownership of the environment is transferred to the generated closure body before entry. The closure body may move any capture fields required by its body; each non-`Copy` capture has a separate internal moved/initialized state, and each `needs_drop` capture has an internal drop flag. On every normal return path, remaining initialized `needs_drop` captures are destroyed exactly once. If the closure body traps, the process aborts and no cleanup is promised. `Fn`/`FnMut` bodies cannot move capture fields; mutation through a capture is permitted only for `FnMut` and follows the closure binding mutability rule.

## 9. Drop elaboration

### 9.1 Drop order

- Local variables are dropped in reverse declaration order on normal scope exit.
- Nested scopes drop before their enclosing scope.
- Function parameters are dropped in reverse parameter order unless moved.
- For a user `Drop` struct, call its `drop(&mut self)` first, then recursively drop fields in reverse declaration order.
- For an enum with user `Drop`, call its destructor first, then drop only the active payload. For an enum without user `Drop`, drop only the active payload.
- Arrays drop elements in reverse index order.
- A moved value is not dropped at the old location.
- Assignment evaluates RHS first, drops the old initialized value, then writes the new value.
- Panic aborts; no drop glue runs during panic.

### 9.2 Drop elaboration algorithm

1. Compute initialization powerset state and `needs_drop` for each local at every exit and CFG join.
2. Create exactly one logical boolean drop flag for every ordinary local with `needs_drop(T)`; initialize false at `StorageLive` (true for owned parameters at function entry), set true after complete initialization, and clear before/when ownership is moved or the value is destroyed. Generated closure environments additionally use the per-capture states/flags defined in §4.3. Optimize physical flags away only after proving their values at every reachable use.
3. Insert `Drop` or `DropIfInitialized` on every normal scope/function exit and loop-control exit.
4. Insert drops for overwritten initialized mutable locals after RHS evaluation and before the new write; use the flag when conditional.
5. Insert enum-tag dispatch for active-payload drop glue.
6. Expand user `Drop` call followed by field/element drop glue.
7. Ensure each initialized owned value is dropped exactly once on every normal path.
8. Verify moved/uninitialized places are never dropped and each flag is cleared after destruction.

Drop elaboration must be idempotent or carry a phase marker preventing duplicate insertion. The post-drop MIR verifier checks that all normal exits have complete drop coverage.

## 10. Diagnostics and test obligations

Use the stable CLI diagnostic assignments; do not introduce a separate `E2xxx` family:

- `E0401`: read of uninitialized or maybe-initialized local.
- `E0402`: use after move.
- `E0403`: unsupported partial move, including an explicit field/payload move that would split ownership.
- `E0404`: conflicting shared/mutable borrow, write, move or drop.
- `E0405`: a safe reference escapes the valid region of its referent.
- `E0406`: invalid `Copy`/`Drop` implementation or destruction rule, including a forbidden direct destructor call.
- `E0407`: invalid reborrow or use of a suspended parent reference.
- `E0408`: invalid closure capture, including a captured safe reference whose referent would not outlive the closure environment.
- `E0409`: assignment to an immutable binding/place.

An invalid payload-extraction pattern on a user-`Drop` enum is `E0504` (pattern/payload rule), while a move from an ordinary place that creates a partial move is `E0403`. Each diagnostic includes the offending use and origin move/borrow/assignment; secondary labels show the loan origin and conflicting access where applicable.

Every diagnostic must include the offending use, the origin move/borrow/assignment and a concise explanation. Secondary labels should show the loan origin and the conflicting access.

Required tests:

- Straight-line moves and reinitialization.
- Branch joins with definite/maybe initialization.
- Loops with moves and reinitialization.
- Shared/shared, shared/mutable and mutable/mutable conflicts.
- Field disjointness and constant/dynamic array indices.
- Reborrows and parent suspension/resumption.
- Last-use NLL cases in straight-line code and branches.
- References passed/returned under explicit and elided lifetimes.
- Invalid local-reference return and valid static/input-reference return.
- Calls holding references for full call duration.
- Closure move captures and captured-reference lifetime; `FnOnce` bodies moving multiple capture fields; exact reverse-order cleanup of remaining captures; no double-drop of moved captures.
- Fat-reference carrier propagation: pointer and length components remain one carrier through assignment, branches, calls, return and `StorageDead`; slice coercion preserves the original loan/region.
- `Drop` ordering on return, break, continue, reassignment and conditional initialization.
- Match payload ownership: Copy payloads, non-Copy payload moves, wildcard retention, unit payload retention and user-`Drop` enum matching; exact destructor counts on every arm.
- Parameter drop flags start initialized; every owned `needs_drop` parameter is destroyed exactly once unless moved onward.
- Drop-flag joins, loop backedges, constant-flag elimination proof and conditional destruction.
- Panic abort behavior (confirm no drop expectations after abort).

Every discovered unsound acceptance becomes a blocker and a minimized regression test. Every false positive in an intended supported pattern receives a minimized conformance test and a documented checker refinement.

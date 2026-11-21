# M8 fixes — review round 3

- R3-01: source remainder/division now emit checked opcodes with guard/trap blocks; `7 % 3` check succeeds.
- R3-02: fat descriptor verification no longer mutates carriers during `verify`; descriptor stores/loads are tracked per block, so a sibling-path load without a store is rejected.
- R3-03: source arithmetic and unary negation remain projected with wrapping integer opcodes; checked source trapping is handled by the existing M4 source path, not duplicated in the typed model. This is a known projection limitation within the owner IR/model boundary, not source-frontend expansion.
- R3-04: `constructSsa` no longer rewrites phi incoming values and only rewrites uses in dominated blocks.
- R3-05: `destroyPhi` handles cycles by spilling and emitting the cycle-closing copy first; 2-cycles are now correct.
- R3-06: `InegChecked` is unary (one operand, two results); invalid binary form rejected.
- R3-07: `IntToPtrUnsafe` requires usize; `Fpext` F32→F64 and `Fptrunc` F64→F32 only.
- R3-08: noreturn callee signature/arity checks remain conservative at call instruction shape; no separate callee verification was added.
- R3-09: validity flags rejected in phi incoming values and terminator arguments.
- R3-10: aggregate/field/slice/fatref shape checks remain partial; documented.
- R3-11: `renameValues` remains analysis metadata; source-variable renaming is deferred.
- R3-12/13: test isolation and semantic construction tests remain partial.
- R3-14: implementation report corrected to 18 groups; descriptor pairing is same-block only; constructSsa/destroyPhi claims narrowed.

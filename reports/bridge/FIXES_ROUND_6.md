# Bridge review round 6 fixes

- F1: completed-module set is populated after successful load; diamond imports reuse the cached module (run=4, no E0202).
- F2: removed blanket `crate` skip; self-import is keyed to the current module identity, child→implicit-root is one E0204, declared-root `use crate` is E0204, and explicit root `use crate::helper` still succeeds.
- F3: let binding scope starts after the initializer, so `let g: i32 = g();` resolves the outer binding.
- F4: root `main` uses the unmangled item target, matching the entry-symbol skip; declared-root `main()` calls compile.
- Added six regressions; bridge contract is now 54 checks.

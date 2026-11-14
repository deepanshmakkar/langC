# Bridge review round 5 fixes

- C1: `src/frontend/package.cpp` now records lexical local bindings with block scope/declaration order; rewrite suppresses imports only for locals actually in scope. Nested shadowing and imported-call probes pass.
- M1: root declared identity is registered in the visiting set before imports; completed modules are distinguished from in-progress modules; root cycles emit one E0204 and suppress cascades.
- M2: `constant.file` is set before `rewriteConst`, so private-const E0203 has the module path/span.
- m1: current gate is 61 checks (header plus 61 PASS rows), not 62.
- m2: `REVIEW_ROUND_3.md` leading artifact removed; `run_checks.sh` uses `git diff --cached --check`; `diff.sha256` is explicitly excluded from `Bridge.diff` but staged as the checksum artifact.

# Bridge review round 4 fixes

- M1 `src/frontend/package.cpp`: same-module calls now set the resolved target and always enqueue call arguments; root `module crate::app;` calls work.
- M2 `rewriteConst`: qualified private const access emits E0203 and does not rewrite.
- M3 import/declaration collision scans constants as well as functions; own-module declarations resolve before imports.
- M4: `Bridge.diff` and `diff.sha256` regenerated after final edits; both self-referential artifacts are excluded from the diff; diff.sha256 is staged as the checksum artifact.
- m1: const declared-type mismatch marks the name failed, preventing duplicate E0301/E0201.
- m2: CTFE limit flag suppresses later E0703; const hops count one depth unit; 200-hop chain emits exactly one E0703.
- m3: bridge contract extended to 40 checks covering same-module calls, arguments, root header, private const initializer, const/import collision, const type mismatch, long chain.

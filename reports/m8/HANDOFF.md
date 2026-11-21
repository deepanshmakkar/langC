# M8 handoff — current state

Project: /home/debianuser/projects/compiler. Work only M8; do not start M9.

Accepted: M1 c0822c638201, M2 bbc0c664abec, M3 57c5cedd73de, M4 5a71cfc85d58, bridge 9d33b23f0620 (+docs b38bcf3970ae, 3d460a165824), M5 5b51fd72436e (+docs e7b860d776a4), M6 2511b8d07d5e (+docs b8f431a), M7 32a68b684dcf (+docs 36e4df34f662 = current HEAD). M8 uncommitted/staged.

M8 authorization: owner amendments m04810 (typed IR/model boundary; source pipeline must stay wired to project-owned SSA/verifier for accepted source; synthetic fixtures for unexpressible families), m06094 (enum payload typed pointer, variant proof by dominating matching make/tag/edge; invalidation), m06286 (provenance root/offset/range; field disjointness; unknown aliases; logical place vs byte range; Copy rules; debug excluded from renaming). Recorded SCOPE.md §12, PROJECT_LEDGER, reports/m8/OWNER_DECISIONS_M8.md, TRACEABILITY.md.

Current M8 tree: staged diff hash before latest fixes was be38ead7…, then C1/M2 edits unstaged; full gate passed 0 failures before C2/M1 design work; no PASS. Files: include/langc/ssa/typed_ir.h, src/ssa/typed.cpp, tests/unit/ssa_ir_test.cpp, CMake, reports/m8/*. C1 enum invalidation now includes AggregateCopy/Move/EnumMake; M2 entry definition push fixed. Do not claim resolved without tests/reviewer.

Latest design review: reports/m8/BLOCKER_DESIGN.md reviewed read-only by del_mwozw12v_ollh, verdict NEEDS_CHANGES 2 critical/8 major/6 minor. Full result in /tmp/acp-delegate/del_mwozw12v_ollh.out (to save reports/m8/REVIEW_DESIGN.md). Key defects:
- C2-1 may-union cannot prove must; need per-key definite state (Variant v vs Unknown), join agreement, kill on any aliasing write. Clobbered sibling path counterexample.
- C2-2 block GEN/transfer must walk in-block writes; same-block store after make currently resurrects.
- C2-3 externally initialized enums (param pointer, tag guard, no make) rejected; need DefinedExternal/owner limitation.
- C2-4 Write must carry enum type identity, not just variant index.
- C2-5 copy/move must generate variant state from definite source.
- C2-6 remove blanket invalidations; keep C1 probes; allow matching guard-block make and unrelated stores.
- C2-7 tag guard must match provenance key, not value ID.
- C2-8 define unreachable state.
- M1-1 roots must be allocation identities; params/load/phi/select/call/int-to-ptr unknown roots alias all. Distinct params cannot be assumed disjoint.
- M1-2 access width per instruction, not pointer value size; reinterpret recalculates pointee.
- M1-3 ptr.offset is element count × sizeof(pointee).
- M1-4 reinterpret provenance must be unknown unless owner approves strengthening (spec 03:106).
- M1-5 include insertvalue, aggregate.make, fatref.store, dynamic mem counts kill whole root.
- M1-6 specify union/ZST/padding/overflow.
- M1-7 provenance through phi cycles needs fixed point/wild.
- S-1 wrong §4 citation; S-2 unknown call already WriteMemory, no owner question; tests missing listed cases.

Current blocker: reports/m8/REMAINING_BLOCKER.md. Next step: revise BLOCKER_DESIGN.md per all findings, save design review, get fresh design PASS, then implement; no M8 gate/commit before PASS.

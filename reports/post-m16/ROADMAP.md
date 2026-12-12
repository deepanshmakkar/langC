# Post-M16 expansion roadmap

Owner authorization D17 (2026-12-01). M1–M16 closed; normative spec read-only.

Milestones (dependency order):

- M17: Source-level loops (`while`, `for`, `break`, `continue`), mutable bindings and assignment, short-circuit `&&`/`||` + control-flow lowering. Closed 2026-12-05 under owner `m00224` (D18); see `reports/m17/FINAL_REPORT.md`.
- M18: Structs and enums (aggregates, construction, field access, pattern matching minimal). In progress under owner `m00885` (D19); see `reports/m18/FINAL_REPORT.md`.
- M19: Arrays, slices, strings (layouts, indexing, bounds, ownership).
- M20: Generics (functions + types, monomorphization).
- M21: Traits (definitions, impls, resolution, coherence).
- M22: Closures (capture, environments, callables).
- M23: Ownership & borrowing checker (moves, borrows, lifetimes, drops).
- M24: Extensive fuzzing infrastructure + regression corpus.
- M25: Benchmarking framework + baseline + optimization evidence.
- M26: Additional optimizations (profile-driven).
- M27: Complete documentation + release.

Each milestone follows existing conventions: scope amendment, implementation, gates, independent review (deepseek/deepseek-flash max), commit, push. No simultaneous feature starts; one milestone at a time.
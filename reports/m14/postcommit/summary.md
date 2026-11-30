# M14 post-commit verification

- Implementation commit: `392368eab82ada52faee59631b5526b63c84d324` (`feat(m14): add graph coloring allocator and deterministic layout`).
- Fresh Debug configure: `reports/m14/postcommit/configure.log` (exit 0).
- Fresh Debug build: `reports/m14/postcommit/build.log` (exit 0).
- Fresh Debug CTest: `reports/m14/postcommit/ctest.log`, `100% tests passed, 0 tests failed out of 32`, 32 tests, 61.77s, exit 0.
- Version contract included in CTest and passed. `langc --version` reports `build: 392368eab82a-dirty` because untracked harness state `.opencode/` remains in the working tree; source and tracked files are clean.
- No source changes after the independently reviewed commit; this acceptance record contains documentation only.

# M11 post-commit verification

Implementation commit: `98bb11cab8d7856ae92e848f35608c6f2ab56f61`.
Base reviewed: `b542756adbdac5b17e70e6ef660e31f7873dc2fd`.

All commands below exited 0.

```text
cmake --preset debug
cmake --build build/debug -j2
ctest --test-dir build/debug --output-on-failure
tests/m11/native_test.sh build/debug/langc
tests/m11/no_llvm_test.sh build/debug/langc
./build/debug/langc version
```

Results:

- Configure/build: PASS.
- CTest: 24/24 PASS.
- Native backend: 42 checks PASS.
- No-LLVM native backend: 8 checks PASS.
- Version: `langc 0.1.0`, build `98bb11cab8d7`, target `x86_64-unknown-linux-gnu`, no `-dirty`.
- Version contract: PASS.
- Tracked working-tree changes after verification: 0.

The pre-existing untracked `.opencode/` directory was temporarily moved inside ignored `.tmp/` only while CMake computed the clean build ID, then restored unchanged. It remains untracked and was never staged or modified. Native/no-LLVM checks also passed with that directory present.

Logs are colocated in this directory. The implementation commit is `98bb11cab8d7856ae92e848f35608c6f2ab56f61`; this acceptance-record commit does not change implementation code.

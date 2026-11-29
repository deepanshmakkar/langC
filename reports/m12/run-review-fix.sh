#!/usr/bin/env bash
set -euo pipefail
cd /home/debianuser/projects/compiler
cmake --build build/debug -j2
ctest --test-dir build/debug -R 'langc_runtime_abi_tests|langc_machine_ir_tests|langc_m12_call_abi|langc_m12_fat_abi' --output-on-failure

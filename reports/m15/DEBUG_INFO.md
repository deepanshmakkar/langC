# M15 static debug-information evidence

Owner `m14065` (D16) authorizes static verification because GDB and usable perf counters are unavailable. Live GDB stepping and usable perf output remain ENVIRONMENT_BLOCKED and are not claimed as passed.

## Checks

- `tests/m15/tooling_test.sh` formats a fixture, emits native assembly with `-g`, and asserts that `.file 1` names the source file, `.loc 1 <line> 1` maps a function entry to its source line, `.cfi_startproc`/`.cfi_endproc` bracket the function, `.cfi_def_cfa_register 6` establishes the frame pointer rule, and `.cfi_def_cfa_offset`/`.cfi_offset` describe prologue/epilogue stacks.
- The same test checks that discovered test functions correspond to emitted mangled functions by compiling and running one isolated executable per test with stable path/name/line output.
- `reports/m15/tooling-test.log` records the automated result.

## Limits

These checks establish structural consistency only. They do not establish debugger stepping, breakpoint hits, runtime stack traces, DWARF variable/type metadata, or performance-counter output. No normative specification was modified to equate the substitutes with the original gates.

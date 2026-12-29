#!/usr/bin/env bash
set -uo pipefail

langc=$1
tmpdir=$(mktemp -d)
trap 'rm -rf "$tmpdir"' EXIT
checks=0
failures=0

expect_rc() {
    local label=$1 expected=$2 actual=$3
    checks=$((checks + 1))
    if [[ $actual -eq $expected ]]; then
        printf 'PASS %s\n' "$label"
    else
        printf 'FAIL %s: expected rc=%s, got rc=%s\n' "$label" "$expected" "$actual"
        failures=$((failures + 1))
    fi
}

expect_text() {
    local label=$1 needle=$2 file=$3
    checks=$((checks + 1))
    if grep -q "$needle" "$file"; then
        printf 'PASS %s\n' "$label"
    else
        printf 'FAIL %s: missing %s\n' "$label" "$needle"
        failures=$((failures + 1))
    fi
}

cat > "$tmpdir/pressure.lang" <<'LANG'
extern "C" fn langc_rt_add_i32(a: i32, b: i32) -> i32;
fn main() -> i32 {
    let result: i32 = unsafe {
        let a0: i64 = 1i64; let a1: i64 = 2i64; let a2: i64 = 3i64; let a3: i64 = 4i64;
        let a4: i64 = 5i64; let a5: i64 = 6i64; let a6: i64 = 7i64; let a7: i64 = 8i64;
        let a8: i64 = 9i64; let a9: i64 = 10i64; let a10: i64 = 11i64; let a11: i64 = 12i64;
        let call: i32 = langc_rt_add_i32(20, 22);
        call + a0 as i32 + a1 as i32 + a2 as i32 + a3 as i32 + a4 as i32 + a5 as i32 +
            a6 as i32 + a7 as i32 + a8 as i32 + a9 as i32 + a10 as i32 + a11 as i32
    };
    return result;
}
LANG

cat > "$tmpdir/branch.lang" <<'LANG'
fn main() -> i32 {
    let left: i32 = 20;
    let right: i32 = 22;
    if left < right { left + right } else { 0 }
}
LANG

cat > "$tmpdir/call_return.lang" <<'LANG'
extern "C" fn langc_rt_add_i32(a: i32, b: i32) -> i32;
fn main() -> i32 {
    let saved: i32 = 7;
    let call: i32 = unsafe { langc_rt_add_i32(20, 22) };
    saved
}
LANG

for allocator in linear graph; do
    if [[ $allocator == graph ]]; then
        export LANGC_RA=graph
    else
        unset LANGC_RA
    fi
    for name in pressure branch call_return; do
        for mode in default no-sched; do
            local_flag=
            if [[ $mode == no-sched ]]; then
                local_flag=--no-sched
            fi
            LANGC_DUMP_BACKEND=allocation "$langc" build "$tmpdir/$name.lang" \
                --backend=native $local_flag -o "$tmpdir/$name-$allocator-$mode" \
                > "$tmpdir/$name-$allocator-$mode.out" \
                2> "$tmpdir/$name-$allocator-$mode.err"
            expect_rc "$name $allocator $mode build" 0 $?
            expect_text "$name $allocator allocator report" "allocator=" \
                "$tmpdir/$name-$allocator-$mode.err"
            "$tmpdir/$name-$allocator-$mode" \
                > "$tmpdir/$name-$allocator-$mode.run" 2>&1
            run_status=$?
            expected=120
            if [[ $name == branch ]]; then
                expected=42
            elif [[ $name == call_return ]]; then
                expected=7
            fi
            expect_rc "$name $allocator $mode run" "$expected" "$run_status"
            "$langc" build "$tmpdir/$name.lang" --backend=native --emit=asm $local_flag \
                -o "$tmpdir/$name-$allocator-$mode.s" \
                > /dev/null 2> "$tmpdir/$name-$allocator-$mode.asm.err"
            expect_rc "$name $allocator $mode asm" 0 $?
            wc -c < "$tmpdir/$name-$allocator-$mode.s" \
                > "$tmpdir/$name-$allocator-$mode.size"
        done
    done
done

expect_text "linear allocator identity" 'allocator=linear-scan' \
    "$tmpdir/pressure-linear-default.err"
expect_text "graph allocator identity" 'allocator=graph-coloring' \
    "$tmpdir/pressure-graph-default.err"
expect_text "CFI start" '.cfi_startproc' \
    "$tmpdir/pressure-graph-default.s"
expect_text "CFI end" '.cfi_endproc' \
    "$tmpdir/pressure-graph-default.s"
expect_text "graph pressure spills" 'spills=[1-9]' \
    "$tmpdir/pressure-graph-default.err"
expect_text "linear pressure spill recorded" 'spills=[0-9]' \
    "$tmpdir/pressure-linear-default.err"
printf 'METRICS allocator corpus=2 fixtures=3 modes\n'
for file in "$tmpdir"/*.err; do
    grep -h 'spills=' "$file" || true
done
for file in "$tmpdir"/*.size; do
    printf 'code-size %s %s bytes\n' "$(basename "$file")" "$(<"$file")"
done

printf 'M14 native comparison checks: %s, failures: %s\n' "$checks" "$failures"
[[ $failures -eq 0 ]]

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
    if [[ $actual -ne $expected ]]; then
        printf 'FAIL %s: expected rc=%s, got rc=%s\n' "$label" "$expected" "$actual"
        failures=$((failures + 1))
    else
        printf 'PASS %s\n' "$label"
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

cat > "$tmpdir/scalars.lang" <<'LANG'
fn main() -> i32 {
    let a: i64 = 20i64 + 2i64;
    let b: u8 = 3u8;
    let c: f32 = 1.5f32 + 2.5f32;
    return (a as i32) + (b as i32) + (c as i32);
}
LANG

cat > "$tmpdir/extern.lang" <<'LANG'
extern "C" fn langc_rt_add_i32(a: i32, b: i32) -> i32;
fn main() -> i32 {
    let result: i32 = unsafe { langc_rt_add_i32(20, 22) };
    return result;
}
LANG

cat > "$tmpdir/bundled.lang" <<'LANG'
use core::i32_add;
use math::f64_is_positive;
fn main() -> i32 {
    let sum: i32 = i32_add(20i32, 22i32);
    let positive: bool = f64_is_positive(1.5);
    if positive { sum } else { 0 }
}
LANG

cat > "$tmpdir/pressure.lang" <<'LANG'
extern "C" fn langc_rt_add_i32(a: i32, b: i32) -> i32;
fn main() -> i32 {
    let result: i32 = unsafe {
        let a0: i64 = 1i64;
        let a1: i64 = 2i64;
        let a2: i64 = 3i64;
        let a3: i64 = 4i64;
        let a4: i64 = 5i64;
        let a5: i64 = 6i64;
        let a6: i64 = 7i64;
        let a7: i64 = 8i64;
        let a8: i64 = 9i64;
        let a9: i64 = 10i64;
        let a10: i64 = 11i64;
        let a11: i64 = 12i64;
        let call: i32 = langc_rt_add_i32(20, 22);
        call + a0 as i32 + a1 as i32 + a2 as i32 + a3 as i32 + a4 as i32 + a5 as i32 +
            a6 as i32 + a7 as i32 + a8 as i32 + a9 as i32 + a10 as i32 + a11 as i32
    };
    return result;
}
LANG

cat > "$tmpdir/unsafe_bad.lang" <<'LANG'
extern "C" fn langc_rt_add_i32(a: i32, b: i32) -> i32;
fn main() -> i32 { return langc_rt_add_i32(20, 22); }
LANG

cat > "$tmpdir/c_abi_bad.lang" <<'LANG'
extern "C" fn takes_unit(x: unit) -> i32;
fn main() -> i32 { return 0; }
LANG

for name in scalars extern bundled pressure; do
    "$langc" check "$tmpdir/$name.lang" > "$tmpdir/$name.check.out" 2> "$tmpdir/$name.check.err"
    expect_rc "$name check" 0 $?
    case $name in
        scalars) expected=29 ;;
        extern|bundled) expected=42 ;;
        pressure) expected=120 ;;
    esac
    for mode in default no-sched; do
        if [[ $mode == no-sched ]]; then
            flag=--no-sched
        else
            flag=
        fi
        "$langc" build "$tmpdir/$name.lang" --backend=native $flag -o "$tmpdir/$name-$mode" \
            > "$tmpdir/$name-$mode.build.out" 2> "$tmpdir/$name-$mode.build.err"
        expect_rc "$name $mode build" 0 $?
        if [[ -x "$tmpdir/$name-$mode" ]]; then
            "$tmpdir/$name-$mode" > "$tmpdir/$name-$mode.run.out" 2> "$tmpdir/$name-$mode.run.err"
            expect_rc "$name $mode run" "$expected" $?
        fi
    done
done

"$langc" check "$tmpdir/unsafe_bad.lang" > /dev/null 2> "$tmpdir/unsafe_bad.err"
expect_rc "unsafe call rejected" 1 $?
expect_text "unsafe call diagnostic" 'E0410' "$tmpdir/unsafe_bad.err"
"$langc" check "$tmpdir/c_abi_bad.lang" > /dev/null 2> "$tmpdir/c_abi_bad.err"
expect_rc "unsupported C ABI rejected" 1 $?
expect_text "unsupported C ABI diagnostic" 'E0701' "$tmpdir/c_abi_bad.err"

"$langc" build "$tmpdir/pressure.lang" --backend=native --emit=asm -o "$tmpdir/pressure.s" \
    > /dev/null 2> "$tmpdir/pressure.asm.err"
expect_rc "pressure asm build" 0 $?
pushes=$(awk '/^\.L/{exit} /^  push r/{n++} END{print n+0}' "$tmpdir/pressure.s")
sub=$(grep -m1 -o 'sub rsp, [0-9]*' "$tmpdir/pressure.s" | awk '{print $3}')
alignment=$(( (8 * (1 + pushes) + sub) % 16 ))
checks=$((checks + 1))
if [[ $alignment -eq 0 ]]; then
    printf 'PASS stack alignment (pushes=%s sub=%s)\n' "$pushes" "$sub"
else
    printf 'FAIL stack alignment (pushes=%s sub=%s alignment=%s)\n' "$pushes" "$sub" "$alignment"
    failures=$((failures + 1))
fi

printf 'M13 source/backend checks: %s, failures: %s\n' "$checks" "$failures"
[[ $failures -eq 0 ]]

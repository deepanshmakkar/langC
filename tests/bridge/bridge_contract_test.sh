#!/usr/bin/env bash
set -u
langc="${1:?usage: bridge_contract_test.sh <langc>}"
langc="$(cd "$(dirname "$langc")" && pwd)/$(basename "$langc")"
mkdir -p "${PWD}/.tmp"
tmpdir="$(mktemp -d "${PWD}/.tmp/langc-bridge.XXXXXX")" || exit 1
trap 'rm -rf "$tmpdir"' EXIT
fail=0
check=0

expect() {
    local name="$1" want="$2" got="$3"
    check=$((check+1))
    if [[ "$got" -eq "$want" ]]; then
        printf 'PASS %s\n' "$name"
    else
        printf 'FAIL %s: expected rc=%s got rc=%s\n' "$name" "$want" "$got"
        fail=$((fail+1))
    fi
}

mkdir -p "$tmpdir/mods"
cat > "$tmpdir/mods/math.lang" <<'LANG'
module mods::math;
pub fn add(a: i32, b: i32) -> i32 { return a + b; }
pub fn answer() -> i32 { return 42; }
fn hidden() -> i32 { return 9; }
LANG
cat > "$tmpdir/mods/other.lang" <<'LANG'
module mods::other;
pub fn plus_one(x: i32) -> i32 { return x + 1; }
LANG
cat > "$tmpdir/main.lang" <<'LANG'
module crate;
use mods::math::add;
use mods::other::plus_one as inc;
fn main() -> i32 { return inc(add(2, 3)); }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/main.lang" >/dev/null 2>"$tmpdir/main.err"
expect "module import check" 0 $?
"$langc" run --module-root="$tmpdir" "$tmpdir/main.lang" >/dev/null 2>"$tmpdir/main.run.err"
expect "module import run" 6 $?
"$langc" build --module-root="$tmpdir" --emit=llvm-ir -o "$tmpdir/main.ll" "$tmpdir/main.lang" >/dev/null 2>&1
expect "module IR build" 0 $?
check=$((check+1)); grep -q 'define i32 @langc_fn_4_mods4_math__add' "$tmpdir/main.ll" && printf 'PASS module symbol\n' || { printf 'FAIL module symbol\n'; fail=$((fail+1)); }

cat > "$tmpdir/private.lang" <<'LANG'
module crate;
use mods::math::hidden;
fn main() -> i32 { return hidden(); }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/private.lang" >/dev/null 2>"$tmpdir/private.err"
expect "private import rejected" 1 $?
check=$((check+1)); grep -q E0203 "$tmpdir/private.err" && printf 'PASS private E0203\n' || { printf 'FAIL private E0203\n'; fail=$((fail+1)); }

cat > "$tmpdir/qualified.lang" <<'LANG'
module crate;
use mods::math::answer;
fn main() -> i32 { return mods::math::answer(); }
LANG
"$langc" run --module-root="$tmpdir" "$tmpdir/qualified.lang" >/dev/null 2>"$tmpdir/qualified.err"
expect "qualified public call" 42 $?

cat > "$tmpdir/mods/a.lang" <<'LANG'
module mods::a;
use mods::b::bee;
pub fn ay() -> i32 { return bee(); }
LANG
cat > "$tmpdir/mods/b.lang" <<'LANG'
module mods::b;
use mods::a::ay;
pub fn bee() -> i32 { return ay(); }
LANG
cat > "$tmpdir/cycle.lang" <<'LANG'
module crate;
use mods::a::ay;
fn main() -> i32 { return ay(); }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/cycle.lang" >/dev/null 2>"$tmpdir/cycle.err"
expect "module cycle rejected" 1 $?
check=$((check+1)); grep -q E0204 "$tmpdir/cycle.err" && printf 'PASS cycle E0204\n' || { printf 'FAIL cycle E0204\n'; fail=$((fail+1)); }

cat > "$tmpdir/missing.lang" <<'LANG'
module crate;
use mods::missing::thing;
fn main() -> i32 { return 0; }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/missing.lang" >/dev/null 2>"$tmpdir/missing.err"
expect "missing module rejected" 1 $?
check=$((check+1)); grep -q E0204 "$tmpdir/missing.err" && printf 'PASS missing E0204\n' || { printf 'FAIL missing E0204\n'; fail=$((fail+1)); }

# A failed module load must not leave the visiting set populated (spurious cycle).
cat > "$tmpdir/mods/bundlefail.lang" <<'LANG'
module core;
pub fn value() -> i32 { return 1; }
LANG
cat > "$tmpdir/mods/faila.lang" <<'LANG'
module mods::faila;
use mods::bundlefail::value;
pub fn go() -> i32 { return value(); }
LANG
cat > "$tmpdir/mods/failb.lang" <<'LANG'
module mods::failb;
use mods::bundlefail::value;
pub fn go() -> i32 { return value(); }
LANG
cat > "$tmpdir/fail_root.lang" <<'LANG'
use mods::faila::go;
use mods::failb::go;
fn main() -> i32 { return 0; }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/fail_root.lang" >/dev/null 2>"$tmpdir/fail_root.err"
expect "failed module reload rejected" 1 $?
check=$((check+1)); grep -q E0204 "$tmpdir/fail_root.err" && ! grep -q 'module cycle' "$tmpdir/fail_root.err" && printf 'PASS failed module no cycle\n' || { printf 'FAIL failed module no cycle\n'; fail=$((fail+1)); }

cat > "$tmpdir/cast.lang" <<'LANG'
fn main() -> i32 {
    let t: i32 = 5 as i32;
    let f: i32 = 0 as i32;
    if t == 5 { 1 } else { if f == 0 { 9 } else { 3 } }
}
LANG
"$langc" run "$tmpdir/cast.lang" >/dev/null 2>"$tmpdir/cast.err"
expect "i32 identity casts run" 1 $?
cat > "$tmpdir/cast_bad.lang" <<'LANG'
fn main() -> i32 { return 1 as f64 as i8; }
LANG
"$langc" check "$tmpdir/cast_bad.lang" >/dev/null 2>"$tmpdir/cast_bad.err"
expect "unsupported cast rejected" 1 $?
check=$((check+1)); grep -q E0701 "$tmpdir/cast_bad.err" && printf 'PASS cast E0701\n' || { printf 'FAIL cast E0701\n'; fail=$((fail+1)); }

cat > "$tmpdir/const.lang" <<'LANG'
const N: i32 = 2 + 3 * 4;
const OK: bool = N == 14;
fn main() -> i32 { if OK { return N; } else { 0 } }
LANG
"$langc" run "$tmpdir/const.lang" >/dev/null 2>"$tmpdir/const.err"
expect "restricted CTFE constant" 14 $?
cat > "$tmpdir/const_cycle.lang" <<'LANG'
const A: i32 = B;
const B: i32 = A;
fn main() -> i32 { return A; }
LANG
"$langc" check "$tmpdir/const_cycle.lang" >/dev/null 2>"$tmpdir/const_cycle.err"
expect "constant cycle rejected" 1 $?
check=$((check+1)); grep -q E0305 "$tmpdir/const_cycle.err" && printf 'PASS constant cycle E0305\n' || { printf 'FAIL constant cycle E0305\n'; fail=$((fail+1)); }


# Module const identity, cycle, and root-crate import.
mkdir -p "$tmpdir/mods"
cat > "$tmpdir/mods/consts.lang" <<'LANG'
module mods::consts;
pub const BASE: i32 = 4;
pub const OWN: i32 = BASE + 1;
LANG
cat > "$tmpdir/const_import.lang" <<'LANG'
use mods::consts::OWN;
const R: i32 = OWN + 1;
fn main() -> i32 { return R; }
LANG
"$langc" run --module-root="$tmpdir" "$tmpdir/const_import.lang" >/dev/null 2>"$tmpdir/const_import.err"
expect "module const import" 6 $?

cat > "$tmpdir/mods/cycle_consts.lang" <<'LANG'
module mods::cycle_consts;
pub const A: i32 = B;
pub const B: i32 = A;
LANG
cat > "$tmpdir/const_module_cycle.lang" <<'LANG'
use mods::cycle_consts::A;
fn main() -> i32 { return A; }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/const_module_cycle.lang" >/dev/null 2>"$tmpdir/const_module_cycle.err"
expect "module const cycle rejected" 1 $?
check=$((check+1)); grep -q E0305 "$tmpdir/const_module_cycle.err" && ! grep -q E0201 "$tmpdir/const_module_cycle.err" && printf 'PASS const cycle one diagnostic\n' || { printf 'FAIL const cycle one diagnostic\n'; fail=$((fail+1)); }

cat > "$tmpdir/root_import.lang" <<'LANG'
module crate;
use crate::helper;
fn helper() -> i32 { return 7; }
fn main() -> i32 { return helper(); }
LANG
"$langc" run "$tmpdir/root_import.lang" >/dev/null 2>"$tmpdir/root_import.err"
expect "root crate import" 7 $?

# CTFE depth cascade: one limit diagnostic, no downstream unknown/type errors.
{
  printf 'const A0: i32 = A1 + 1;\n'
  for i in $(seq 1 59); do j=$((i+1)); printf 'const A%s: i32 = A%s + 1;\n' "$i" "$j"; done
  printf 'const A60: i32 = 1;\nfn main() -> i32 { return A0; }\n'
} > "$tmpdir/const_depth.lang"
"$langc" check "$tmpdir/const_depth.lang" >/dev/null 2>"$tmpdir/const_depth.err"
expect "constant depth limit" 1 $?
check=$((check+1)); grep -q E0703 "$tmpdir/const_depth.err" && ! grep -q E0305 "$tmpdir/const_depth.err" && ! grep -q E0201 "$tmpdir/const_depth.err" && printf 'PASS constant limit no cascade\n' || { printf 'FAIL constant limit no cascade\n'; fail=$((fail+1)); }

# Unreadable module: path-specific human diagnostic, no root-source snippet.
cat > "$tmpdir/unreadable.lang" <<'LANG'
use mods::math::add;
fn main() -> i32 { return add(1, 2); }
LANG
mkdir -p "$tmpdir/broken/mods"
mkdir -p "$tmpdir/broken/mods/math.lang"
"$langc" check --module-root="$tmpdir/broken" "$tmpdir/unreadable.lang" >/dev/null 2>"$tmpdir/unreadable.err"
expect "unreadable module rejected" 1 $?
check=$((check+1)); grep -q 'math.lang' "$tmpdir/unreadable.err" && ! grep -q '^ *|' "$tmpdir/unreadable.err" && printf 'PASS unreadable module path\n' || { printf 'FAIL unreadable module path\n'; fail=$((fail+1)); }

# Bundled paths are reserved; unimplemented items still diagnose E0701.
cat > "$tmpdir/bundled.lang" <<'LANG'
use core::absent_item;
fn main() -> i32 { return 0; }
LANG
"$langc" check "$tmpdir/bundled.lang" >/dev/null 2>"$tmpdir/bundled.err"
expect "bundled path rejected" 1 $?
check=$((check+1)); grep -Eq 'E0701|E0201' "$tmpdir/bundled.err" && printf 'PASS bundled path E0701/E0201\n' || { printf 'FAIL bundled path E0701/E0201\n'; fail=$((fail+1)); }

# Module JSON span points at the module file.
cat > "$tmpdir/json_module.lang" <<'LANG'
use mods::bad::thing;
fn main() -> i32 { return 0; }
LANG
mkdir -p "$tmpdir/mods"
cat > "$tmpdir/mods/bad.lang" <<'LANG'
module mods::bad;
pub fn thing() -> i32 { return unknown_name; }
LANG
"$langc" check --module-root="$tmpdir" --diagnostic-format=json "$tmpdir/json_module.lang" >/dev/null 2>"$tmpdir/json_module.err"
expect "module JSON diagnostic" 1 $?
check=$((check+1)); grep -q 'mods/bad.lang' "$tmpdir/json_module.err" && printf 'PASS module JSON file\n' || { printf 'FAIL module JSON file\n'; fail=$((fail+1)); }


# Same-module calls and argument rewriting.
cat > "$tmpdir/mods/selfcall.lang" <<'LANG'
module mods::selfcall;
pub fn go() -> i32 { return helper(); }
fn helper() -> i32 { return 3; }
LANG
cat > "$tmpdir/selfcall.lang" <<'LANG'
use mods::selfcall::go;
fn main() -> i32 { return go(); }
LANG
"$langc" run --module-root="$tmpdir" "$tmpdir/selfcall.lang" >/dev/null 2>"$tmpdir/selfcall.err"
expect "same-module call" 3 $?

cat > "$tmpdir/callarg.lang" <<'LANG'
use mods::consts::OWN;
fn id(x: i32) -> i32 { return x; }
fn main() -> i32 { return id(OWN); }
LANG
"$langc" run --module-root="$tmpdir" "$tmpdir/callarg.lang" >/dev/null 2>"$tmpdir/callarg.err"
expect "call argument rewrite" 5 $?

cat > "$tmpdir/root_header.lang" <<'LANG'
module crate::app;
fn helper() -> i32 { return 8; }
fn main() -> i32 { return helper(); }
LANG
"$langc" run --module-root="$tmpdir" "$tmpdir/root_header.lang" >/dev/null 2>"$tmpdir/root_header.err"
expect "root header call" 8 $?

# Private const cannot leak through a const initializer.
cat > "$tmpdir/mods/priv.lang" <<'LANG'
module mods::priv;
const SECRET: i32 = 9;
pub const OPEN: i32 = 2;
LANG
cat > "$tmpdir/mods/sneaky.lang" <<'LANG'
module mods::sneaky;
use mods::priv::OPEN;
const STOLEN: i32 = mods::priv::SECRET + OPEN;
pub fn peek() -> i32 { return STOLEN; }
LANG
cat > "$tmpdir/sneaky.lang" <<'LANG'
use mods::sneaky::peek;
fn main() -> i32 { return peek(); }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/sneaky.lang" >/dev/null 2>"$tmpdir/sneaky.err"
expect "private const initializer rejected" 1 $?
check=$((check+1)); grep -q E0203 "$tmpdir/sneaky.err" && printf 'PASS private const E0203\n' || { printf 'FAIL private const E0203\n'; fail=$((fail+1)); }

# Import vs const declaration collision.
cat > "$tmpdir/mods/collide.lang" <<'LANG'
module mods::collide;
use mods::consts::OWN as LOCAL;
pub const LOCAL: i32 = 100;
pub fn pick() -> i32 { return LOCAL; }
LANG
cat > "$tmpdir/collide.lang" <<'LANG'
use mods::collide::pick;
fn main() -> i32 { return pick(); }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/collide.lang" >/dev/null 2>"$tmpdir/collide.err"
expect "const import collision rejected" 1 $?
check=$((check+1)); grep -q E0202 "$tmpdir/collide.err" && printf 'PASS const import collision E0202\n' || { printf 'FAIL const import collision E0202\n'; fail=$((fail+1)); }

# Const declared-type mismatch poisons downstream use.
cat > "$tmpdir/const_bad.lang" <<'LANG'
const BAD: bool = 5;
const REF: i32 = BAD;
fn main() -> i32 { return BAD; }
LANG
"$langc" check "$tmpdir/const_bad.lang" >/dev/null 2>"$tmpdir/const_bad.err"
expect "const declared type rejected" 1 $?
check=$((check+1)); test "$(grep -c E0301 "$tmpdir/const_bad.err")" -eq 1 && ! grep -q E0201 "$tmpdir/const_bad.err" && printf 'PASS const type one diagnostic\n' || { printf 'FAIL const type one diagnostic\n'; fail=$((fail+1)); }

# CTFE signed-minimum remainder traps like the runtime; legal minimum spellings are accepted.
cat > "$tmpdir/const_rem_min.lang" <<'LANG'
const R: i32 = -2147483648 % -1;
fn main() -> i32 { return R; }
LANG
"$langc" check "$tmpdir/const_rem_min.lang" >/dev/null 2>"$tmpdir/const_rem_min.err"
expect "const min remainder rejected" 1 $?
check=$((check+1)); test "$(grep -c E0305 "$tmpdir/const_rem_min.err")" -eq 1 && printf 'PASS const min remainder one E0305\n' || { printf 'FAIL const min remainder one E0305\n'; fail=$((fail+1)); }

for spelling in "-0x80000000" "-2_147_483_648" "-2147483648i32" "-2147483648"; do
  printf 'const R: i32 = %s;\nfn main() -> i32 { if R == -2147483648 { return 3; } else { return 4; } }\n' "$spelling" > "$tmpdir/const_min_lit.lang"
  "$langc" run "$tmpdir/const_min_lit.lang" >/dev/null 2>"$tmpdir/const_min_lit.err"
  expect "min literal $spelling" 3 $?
  check=$((check+1)); test ! -s "$tmpdir/const_min_lit.err" && printf 'PASS min literal %s stderr\n' "$spelling" || { printf 'FAIL min literal %s stderr\n' "$spelling"; fail=$((fail+1)); }
done

# CTFE negation of INT32_MIN overflows like the runtime.
negation=0
for body in 'const B: i32 = -(-2147483648);' 'const B: i32 = --2147483648;' 'const A: i32 = -2147483648;
const B: i32 = -A;'; do
  negation=$((negation+1))
  printf '%s\nfn main() -> i32 { return B; }\n' "$body" > "$tmpdir/const_neg_overflow.lang"
  "$langc" check "$tmpdir/const_neg_overflow.lang" >/dev/null 2>"$tmpdir/const_neg_overflow.err"
  expect "const negation overflow $negation" 1 $?
  check=$((check+1)); test "$(grep -c E0305 "$tmpdir/const_neg_overflow.err")" -eq 1 && printf 'PASS const negation overflow %s one E0305\n' "$negation" || { printf 'FAIL const negation overflow %s one E0305\n' "$negation"; fail=$((fail+1)); }
done
cat > "$tmpdir/const_positive_min.lang" <<'LANG'
const R: i32 = 2147483648;
fn main() -> i32 { return R; }
LANG
"$langc" check "$tmpdir/const_positive_min.lang" >/dev/null 2>"$tmpdir/const_positive_min.err"
expect "positive minimum out of range" 1 $?
check=$((check+1)); grep -q E0305 "$tmpdir/const_positive_min.err" && printf 'PASS positive minimum E0305\n' || { printf 'FAIL positive minimum E0305\n'; fail=$((fail+1)); }

# CTFE checks the unselected if branch for names and arm type, without evaluating it.
cat > "$tmpdir/const_if_mismatch.lang" <<'LANG'
const C: i32 = if true { 1 } else { true };
fn main() -> i32 { return C; }
LANG
"$langc" check "$tmpdir/const_if_mismatch.lang" >/dev/null 2>"$tmpdir/const_if_mismatch.err"
expect "const if untaken arm type" 1 $?
check=$((check+1)); test "$(grep -c E0301 "$tmpdir/const_if_mismatch.err")" -eq 1 && printf 'PASS const if one E0301\n' || { printf 'FAIL const if one E0301\n'; fail=$((fail+1)); }
cat > "$tmpdir/const_if_missing.lang" <<'LANG'
const C: i32 = if true { 1 } else { missing };
fn main() -> i32 { return C; }
LANG
"$langc" check "$tmpdir/const_if_missing.lang" >/dev/null 2>"$tmpdir/const_if_missing.err"
expect "const if untaken name" 1 $?
check=$((check+1)); test "$(grep -c E0201 "$tmpdir/const_if_missing.err")" -eq 1 && printf 'PASS const if one E0201\n' || { printf 'FAIL const if one E0201\n'; fail=$((fail+1)); }
cat > "$tmpdir/const_if_valid.lang" <<'LANG'
const C: i32 = if true { 1 } else { 2 };
fn main() -> i32 { if C == 1 { return 7; } else { return 8; } }
LANG
"$langc" run "$tmpdir/const_if_valid.lang" >/dev/null 2>"$tmpdir/const_if_valid.err"
expect "const if valid arms" 7 $?
cat > "$tmpdir/const_if_dead_call.lang" <<'LANG'
fn f() -> i32 { return 1; }
const C: i32 = if true { 1 } else { f() };
fn main() -> i32 { return C; }
LANG
"$langc" check "$tmpdir/const_if_dead_call.lang" >/dev/null 2>"$tmpdir/const_if_dead_call.err"
expect "const if dead call" 1 $?
check=$((check+1)); test "$(grep -c E0305 "$tmpdir/const_if_dead_call.err")" -eq 1 && printf 'PASS const if dead call one E0305\n' || { printf 'FAIL const if dead call one E0305\n'; fail=$((fail+1)); }
for spelling in "-0x80000000" "-2_147_483_648" "-2147483648i32" "-2147483648"; do
  printf 'const C: i32 = if true { 1 } else { %s };\nfn main() -> i32 { if C == 1 { return 3; } else { return 4; } }\n' "$spelling" > "$tmpdir/const_if_min_lit.lang"
  "$langc" run "$tmpdir/const_if_min_lit.lang" >/dev/null 2>"$tmpdir/const_if_min_lit.err"
  expect "const if dead min $spelling" 3 $?
  check=$((check+1)); test ! -s "$tmpdir/const_if_min_lit.err" && printf 'PASS const if dead min %s stderr\n' "$spelling" || { printf 'FAIL const if dead min %s stderr\n' "$spelling"; fail=$((fail+1)); }
done
cat > "$tmpdir/const_if_positive_min.lang" <<'LANG'
const C: i32 = if true { 1 } else { 2147483648 };
fn main() -> i32 { return C; }
LANG
"$langc" check "$tmpdir/const_if_positive_min.lang" >/dev/null 2>"$tmpdir/const_if_positive_min.err"
expect "const if dead positive min" 1 $?
check=$((check+1)); test "$(grep -c E0305 "$tmpdir/const_if_positive_min.err")" -eq 1 && printf 'PASS const if dead positive min one E0305\n' || { printf 'FAIL const if dead positive min one E0305\n'; fail=$((fail+1)); }

# Deep unselected branches hit the documented CTFE depth limit rather than being silently accepted.
deep_unary=""
for _ in $(seq 1 130); do deep_unary="${deep_unary}-"; done
printf 'const C: i32 = if true { 1 } else { %smissing };\nfn main() -> i32 { return C; }\n' "$deep_unary" > "$tmpdir/const_if_deep_name.lang"
"$langc" check "$tmpdir/const_if_deep_name.lang" >/dev/null 2>"$tmpdir/const_if_deep_name.err"
expect "const if deep dead name" 1 $?
check=$((check+1)); test "$(grep -c E0703 "$tmpdir/const_if_deep_name.err")" -eq 1 && ! grep -q E0201 "$tmpdir/const_if_deep_name.err" && printf 'PASS const if deep one E0703\n' || { printf 'FAIL const if deep one E0703\n'; fail=$((fail+1)); }
deep_expr="1"
for _ in $(seq 1 140); do deep_expr="$deep_expr + 1"; done
printf 'const C: bool = if true { true } else { %s };\nfn main() -> i32 { return 0; }\n' "$deep_expr" > "$tmpdir/const_if_deep_mismatch.lang"
"$langc" check "$tmpdir/const_if_deep_mismatch.lang" >/dev/null 2>"$tmpdir/const_if_deep_mismatch.err"
expect "const if deep mismatch" 1 $?
check=$((check+1)); test "$(grep -c E0703 "$tmpdir/const_if_deep_mismatch.err")" -eq 1 && ! grep -q E0301 "$tmpdir/const_if_deep_mismatch.err" && printf 'PASS const if deep mismatch one E0703\n' || { printf 'FAIL const if deep mismatch one E0703\n'; fail=$((fail+1)); }
deep_call="f()"
for _ in $(seq 1 140); do deep_call="$deep_call + 1"; done
printf 'fn f() -> i32 { return 1; }\nconst C: i32 = if true { 1 } else { %s };\nfn main() -> i32 { return C; }\n' "$deep_call" > "$tmpdir/const_if_deep_call.lang"
"$langc" check "$tmpdir/const_if_deep_call.lang" >/dev/null 2>"$tmpdir/const_if_deep_call.err"
expect "const if deep dead call" 1 $?
check=$((check+1)); test "$(grep -c E0703 "$tmpdir/const_if_deep_call.err")" -eq 1 && ! grep -q E0305 "$tmpdir/const_if_deep_call.err" && printf 'PASS const if deep call one E0703\n' || { printf 'FAIL const if deep call one E0703\n'; fail=$((fail+1)); }

# A known function item is a non-constant operation, not an unknown name.
cat > "$tmpdir/const_function.lang" <<'LANG'
fn f() -> i32 { return 1; }
const R: i32 = f;
fn main() -> i32 { return R; }
LANG
"$langc" check "$tmpdir/const_function.lang" >/dev/null 2>"$tmpdir/const_function.err"
expect "const function item" 1 $?
check=$((check+1)); test "$(grep -c E0305 "$tmpdir/const_function.err")" -eq 1 && grep -q '`f`' "$tmpdir/const_function.err" && printf 'PASS const function one E0305\n' || { printf 'FAIL const function one E0305\n'; fail=$((fail+1)); }
cat > "$tmpdir/const_unknown.lang" <<'LANG'
const R: i32 = nope;
fn main() -> i32 { return R; }
LANG
"$langc" check "$tmpdir/const_unknown.lang" >/dev/null 2>"$tmpdir/const_unknown.err"
expect "const unknown name" 1 $?
check=$((check+1)); test "$(grep -c E0201 "$tmpdir/const_unknown.err")" -eq 1 && printf 'PASS const unknown one E0201\n' || { printf 'FAIL const unknown one E0201\n'; fail=$((fail+1)); }

# Module const type mismatch points at the definition file and span.
cat > "$tmpdir/mods/badconst.lang" <<'LANG'
module mods::badconst;
pub const BAD: bool = 5;
LANG
cat > "$tmpdir/const_module_type.lang" <<'LANG'
use mods::badconst::BAD;
fn main() -> i32 { return 0; }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/const_module_type.lang" >/dev/null 2>"$tmpdir/const_module_type.err"
expect "module const type rejected" 1 $?
check=$((check+1)); grep -q 'badconst.lang:2:' "$tmpdir/const_module_type.err" && ! grep -q 'const_module_type.lang:' "$tmpdir/const_module_type.err" && test "$(grep -c E0301 "$tmpdir/const_module_type.err")" -eq 1 && printf 'PASS module const type span\n' || { printf 'FAIL module const type span\n'; fail=$((fail+1)); }
"$langc" check --module-root="$tmpdir" --diagnostic-format=json "$tmpdir/const_module_type.lang" >/dev/null 2>"$tmpdir/const_module_type_json.err"
expect "module const type JSON" 1 $?
check=$((check+1)); grep -q 'badconst.lang"' "$tmpdir/const_module_type_json.err" && grep -q '"line":2' "$tmpdir/const_module_type_json.err" && printf 'PASS module const type JSON span\n' || { printf 'FAIL module const type JSON span\n'; fail=$((fail+1)); }

# 200-hop forward const chain: one limit diagnostic.
{
  printf 'const B0: i32 = B1 + 1;\n'
  for i in $(seq 1 199); do j=$((i+1)); printf 'const B%s: i32 = B%s + 1;\n' "$i" "$j"; done
  printf 'const B200: i32 = 1;\nfn main() -> i32 { return B0; }\n'
} > "$tmpdir/const_long.lang"
"$langc" check "$tmpdir/const_long.lang" >/dev/null 2>"$tmpdir/const_long.err"
expect "long const chain limit" 1 $?
check=$((check+1)); test "$(grep -c E0703 "$tmpdir/const_long.err")" -eq 1 && ! grep -q E0305 "$tmpdir/const_long.err" && ! grep -q E0201 "$tmpdir/const_long.err" && printf 'PASS long const one E0703\n' || { printf 'FAIL long const one E0703\n'; fail=$((fail+1)); }


# Lexical shadowing must not rewrite locals or suppress imported calls incorrectly.
cat > "$tmpdir/mods/shadow.lang" <<'LANG'
module mods::shadow;
pub const X: i32 = 10;
pub fn f() -> i32 { return 5; }
LANG
cat > "$tmpdir/shadow.lang" <<'LANG'
use mods::shadow::X;
fn main() -> i32 { let a = { let X: i32 = 1; X } + 2; return a; }
LANG
"$langc" run --module-root="$tmpdir" "$tmpdir/shadow.lang" >/dev/null 2>"$tmpdir/shadow.err"
expect "nested local shadow" 3 $?
cat > "$tmpdir/shadow_call.lang" <<'LANG'
use mods::shadow::f as g;
fn main() -> i32 { let a = { let g: i32 = 1; g }; return g() + a; }
LANG
"$langc" run --module-root="$tmpdir" "$tmpdir/shadow_call.lang" >/dev/null 2>"$tmpdir/shadow_call.err"
expect "shadowed local then imported call" 6 $?

# Root declared identity participates in cycle detection; exactly one cycle diagnostic.
cat > "$tmpdir/mods/child_cycle.lang" <<'LANG'
module mods::child_cycle;
use app::helper;
pub fn go() -> i32 { return helper() + 1; }
LANG
cat > "$tmpdir/app_cycle.lang" <<'LANG'
module app;
use mods::child_cycle::go;
fn helper() -> i32 { return 10; }
fn main() -> i32 { return go(); }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/app_cycle.lang" >/dev/null 2>"$tmpdir/app_cycle.err"
expect "root cycle rejected" 1 $?
check=$((check+1)); test "$(grep -c E0204 "$tmpdir/app_cycle.err")" -eq 1 && printf 'PASS root cycle one E0204\n' || { printf 'FAIL root cycle one E0204\n'; fail=$((fail+1)); }

# Private const initializer diagnostic carries the module file and span.
cat > "$tmpdir/mods/priv2.lang" <<'LANG'
module mods::priv2;
const SECRET: i32 = 9;
pub const OPEN: i32 = 2;
LANG
cat > "$tmpdir/mods/sneaky2.lang" <<'LANG'
module mods::sneaky2;
use mods::priv2::OPEN;
const STOLEN: i32 = mods::priv2::SECRET + OPEN;
pub fn peek() -> i32 { return STOLEN; }
LANG
cat > "$tmpdir/sneaky2.lang" <<'LANG'
use mods::sneaky2::peek;
fn main() -> i32 { return peek(); }
LANG
"$langc" check --module-root="$tmpdir" --diagnostic-format=json "$tmpdir/sneaky2.lang" >/dev/null 2>"$tmpdir/sneaky2.err"
expect "private const initializer JSON" 1 $?
check=$((check+1)); grep -q 'sneaky2.lang"' "$tmpdir/sneaky2.err" && grep -q '"line":3' "$tmpdir/sneaky2.err" && printf 'PASS private const span\n' || { printf 'FAIL private const span\n'; fail=$((fail+1)); }


# Diamond module graph loads once.
mkdir -p "$tmpdir/mods"
cat > "$tmpdir/mods/common.lang" <<'LANG'
module mods::common;
pub fn c() -> i32 { return 2; }
LANG
cat > "$tmpdir/mods/da.lang" <<'LANG'
module mods::da;
use mods::common::c;
pub fn a() -> i32 { return c(); }
LANG
cat > "$tmpdir/mods/db.lang" <<'LANG'
module mods::db;
use mods::common::c;
pub fn b() -> i32 { return c(); }
LANG
cat > "$tmpdir/diamond.lang" <<'LANG'
use mods::da::a;
use mods::db::b;
fn main() -> i32 { return a() + b(); }
LANG
"$langc" run --module-root="$tmpdir" "$tmpdir/diamond.lang" >/dev/null 2>"$tmpdir/diamond.err"
expect "diamond module graph" 4 $?

# Implicit-root child import is a cycle; explicit crate self-import still works.
cat > "$tmpdir/mods/dchild.lang" <<'LANG'
module mods::dchild;
use crate::helper;
pub fn go() -> i32 { return helper() + 1; }
LANG
cat > "$tmpdir/root_cycle2.lang" <<'LANG'
use mods::dchild::go;
pub fn helper() -> i32 { return 10; }
fn main() -> i32 { return go(); }
LANG
"$langc" check --module-root="$tmpdir" "$tmpdir/root_cycle2.lang" >/dev/null 2>"$tmpdir/root_cycle2.err"
expect "implicit root cycle rejected" 1 $?
check=$((check+1)); test "$(grep -c E0204 "$tmpdir/root_cycle2.err")" -eq 1 && printf 'PASS implicit root cycle E0204\n' || { printf 'FAIL implicit root cycle E0204\n'; fail=$((fail+1)); }

cat > "$tmpdir/root_self.lang" <<'LANG'
module crate;
use crate::helper;
fn helper() -> i32 { return 7; }
fn main() -> i32 { return helper(); }
LANG
"$langc" run "$tmpdir/root_self.lang" >/dev/null 2>"$tmpdir/root_self.err"
expect "crate self-import" 7 $?

# Declared-root use of crate is an error.
cat > "$tmpdir/declared_crate.lang" <<'LANG'
module appx;
use crate::helper;
fn helper() -> i32 { return 7; }
fn main() -> i32 { return helper(); }
LANG
"$langc" check "$tmpdir/declared_crate.lang" >/dev/null 2>"$tmpdir/declared_crate.err"
expect "declared root crate import rejected" 1 $?
check=$((check+1)); grep -q E0204 "$tmpdir/declared_crate.err" && printf 'PASS declared crate E0204\n' || { printf 'FAIL declared crate E0204\n'; fail=$((fail+1)); }

# Initializer shadowing resolves the outer binding.
cat > "$tmpdir/init_shadow.lang" <<'LANG'
use mods::common::c as g;
fn main() -> i32 { let g: i32 = g(); return g; }
LANG
"$langc" run --module-root="$tmpdir" "$tmpdir/init_shadow.lang" >/dev/null 2>"$tmpdir/init_shadow.err"
expect "initializer shadow" 2 $?

# Declared-root main item target.
cat > "$tmpdir/declared_main.lang" <<'LANG'
module appm;
fn a() -> i32 { return main(); }
fn main() -> i32 { return 0; }
LANG
"$langc" check "$tmpdir/declared_main.lang" >/dev/null 2>"$tmpdir/declared_main.err"
expect "declared root main call" 0 $?

printf 'Bridge contract checks: %s, failures: %s\n' "$check" "$fail"
[[ "$fail" -eq 0 ]]

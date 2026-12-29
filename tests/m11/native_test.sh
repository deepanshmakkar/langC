#!/usr/bin/env bash
set -euo pipefail

langc="$1"
case "$langc" in
    /*) ;;
    *) langc="$(cd "$(dirname "$langc")" && pwd)/$(basename "$langc")" ;;
esac
root="$(cd "$(dirname "$0")/../.." && pwd)"
tmpdir="$(mktemp -d "$root/.tmp/langc-m11.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

checks=0
failures=0
check() {
    local name="$1" expected="$2"
    shift 2
    checks=$((checks + 1))
    set +e
    "$@" >"$tmpdir/out" 2>"$tmpdir/err"
    local actual=$?
    set -e
    if [ "$actual" -ne "$expected" ]; then
        echo "FAIL $name: expected rc=$expected, got rc=$actual"
        cat "$tmpdir/out" "$tmpdir/err"
        failures=$((failures + 1))
    else
        echo "PASS $name"
    fi
}
check_grep() {
    local name="$1" pattern="$2" file="$3"
    checks=$((checks + 1))
    if grep -Eq "$pattern" "$file"; then
        echo "PASS $name"
    else
        echo "FAIL $name: missing $pattern"
        failures=$((failures + 1))
    fi
}
check_no_grep() {
    local name="$1" pattern="$2" file="$3"
    checks=$((checks + 1))
    if grep -Eq "$pattern" "$file"; then
        echo "FAIL $name: found $pattern"
        failures=$((failures + 1))
    else
        echo "PASS $name"
    fi
}

cat >"$tmpdir/constant.lang" <<'LANG'
fn main() -> i32 { return 5; }
LANG
cat >"$tmpdir/locals.lang" <<'LANG'
fn main() -> i32 {
    let x: i32 = 2;
    let y: i32 = 3;
    if x < y { return x + y; } else { return y - x; }
}
LANG
cat >"$tmpdir/negative.lang" <<'LANG'
fn main() -> i32 { return -5; }
LANG
cat >"$tmpdir/negative_local.lang" <<'LANG'
fn main() -> i32 { let x: i32 = 5; return -x; }
LANG
cat >"$tmpdir/multiplication.lang" <<'LANG'
fn main() -> i32 { return 6 * 7; }
LANG
cat >"$tmpdir/overflow.lang" <<'LANG'
fn main() -> i32 { return 2147483647 + 1; }
LANG
cat >"$tmpdir/neg_overflow.lang" <<'LANG'
fn main() -> i32 { let x: i32 = -2147483647 - 1; return -x; }
LANG
cat >"$tmpdir/divzero.lang" <<'LANG'
fn main() -> i32 { return 5 / 0; }
LANG
cat >"$tmpdir/overflow_div.lang" <<'LANG'
fn main() -> i32 { return -2147483648 / -1; }
LANG
cat >"$tmpdir/division.lang" <<'LANG'
fn main() -> i32 { return 20 / 4; }
LANG
cat >"$tmpdir/remainder.lang" <<'LANG'
fn main() -> i32 { return 10 % 3; }
LANG
cat >"$tmpdir/unit.lang" <<'LANG'
fn main() -> unit {}
LANG
cat >"$tmpdir/call.lang" <<'LANG'
fn helper(x: i32) -> i32 { return x; }
fn main() -> i32 { return helper(1); }
LANG
cat >"$tmpdir/parameter.lang" <<'LANG'
fn helper(x: i32) -> i32 { return x; }
fn main() -> i32 { return 0; }
LANG
cat >"$tmpdir/float.lang" <<'LANG'
fn main() -> f64 { return 1.5 as i8; }
LANG

for name in constant negative negative_local multiplication overflow neg_overflow divzero overflow_div division remainder unit; do
    case "$name" in
        constant) expected=5 ;;
        negative|negative_local) expected=251 ;;
        multiplication) expected=42 ;;
        overflow|neg_overflow|divzero|overflow_div) expected=132 ;;
        division) expected=5 ;;
        remainder) expected=1 ;;
        unit) expected=0 ;;
    esac
    check "$name native build" 0 "$langc" build "$tmpdir/$name.lang" --backend=native -o "$tmpdir/$name"
    check "$name native run" "$expected" "$tmpdir/$name"
done
check "native CLI run" 5 "$langc" run "$tmpdir/division.lang" --backend=native
check "native CLI trap status" 132 "$langc" run "$tmpdir/divzero.lang" --backend=native
check "locals native build" 0 "$langc" build "$tmpdir/locals.lang" --backend=native -o "$tmpdir/locals"
check "locals native run" 5 "$tmpdir/locals"
check "calls native build" 0 "$langc" build "$tmpdir/call.lang" --backend=native -o "$tmpdir/call"
check "calls native run" 1 "$tmpdir/call"
check "parameters native build" 0 "$langc" build "$tmpdir/parameter.lang" --backend=native -o "$tmpdir/parameter"
check "parameters no LLVM library" 0 test -x "$tmpdir/parameter"
check "floating point frontend deferred" 1 "$langc" build "$tmpdir/float.lang" --backend=native -o "$tmpdir/float"
check_grep "floating point diagnostic" 'E0701' "$tmpdir/err"
check "assembly emit" 0 "$langc" build "$tmpdir/constant.lang" --backend=native --emit=asm -o "$tmpdir/program.s"
check "machine IR emit" 0 "$langc" build "$tmpdir/constant.lang" --backend=native --emit=machine-ir -o "$tmpdir/program.mir"
check "assembly option conflict" 2 "$langc" build "$tmpdir/constant.lang" --emit=asm -o "$tmpdir/x.s"
check "machine IR option conflict" 2 "$langc" build "$tmpdir/constant.lang" --emit=machine-ir -o "$tmpdir/x.mir"
check "native LLVM IR conflict" 2 "$langc" build "$tmpdir/constant.lang" --backend=native --emit=llvm-ir -o "$tmpdir/x.ll"
check_grep "GNU stack" '\.note\.GNU-stack' "$tmpdir/program.s"
check_no_grep "explicit frame teardown" '\bleave\b' "$tmpdir/program.s"
check_grep "machine descriptor" '^function ' "$tmpdir/program.mir"
nm -u "$tmpdir/constant" >"$tmpdir/undefined"
readelf -d "$tmpdir/constant" >"$tmpdir/dynamic"
check_no_grep "no LLVM symbols" 'LLVM|llvm|__lang' "$tmpdir/undefined"
check_no_grep "no LLVM library" 'LLVM|llvm' "$tmpdir/dynamic"

if [ "$failures" -ne 0 ]; then
    echo "$failures failures in $checks checks"
    exit 1
fi
echo "native backend tests passed ($checks checks)"

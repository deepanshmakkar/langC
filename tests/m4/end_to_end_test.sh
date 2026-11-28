#!/usr/bin/env bash
set -euo pipefail

langc="$1"
case "$langc" in
    /*) ;;
    *) langc="$(cd "$(dirname "$langc")" && pwd)/$(basename "$langc")" ;;
esac
root="$(cd "$(dirname "$0")/../.." && pwd)"
tmp_root="$root/.tmp"
mkdir -p "$tmp_root"
tmpdir="$(mktemp -d "$tmp_root/langc-m4.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

failures=0
checks=0

check() {
    checks=$((checks + 1))
    local name="$1"
    local expected="$2"
    shift 2
    set +e
    "$@" >"$tmpdir/out" 2>"$tmpdir/err"
    local actual=$?
    set -e
    if [ "$actual" -ne "$expected" ]; then
        echo "FAIL $name: expected rc=$expected, got rc=$actual"
        cat "$tmpdir/out" "$tmpdir/err"
        failures=$((failures + 1))
        return 1
    fi
    echo "PASS $name"
}

check_grep() {
    checks=$((checks + 1))
    local name="$1"
    local pattern="$2"
    local file="$3"
    if grep -Eq "$pattern" "$file"; then
        echo "PASS $name"
    else
        echo "FAIL $name"
        cat "$file"
        failures=$((failures + 1))
    fi
}

cat >"$tmpdir/good.lang" <<'LANG'
fn main() -> i32 {
    let x: i32 = 2;
    let y: i32 = 3;
    if x < y {
        return x + y;
    } else {
        return y - x;
    }
}
LANG
cat >"$tmpdir/unit.lang" <<'LANG'
fn main() -> unit {
    let x: i32 = 1;
}
LANG
cat >"$tmpdir/fact.lang" <<'LANG'
fn fact(n: i32) -> i32 {
    if n <= 1 {
        return 1;
    } else {
        return n * fact(n - 1);
    }
}
fn main() -> i32 {
    return fact(5);
}
LANG
cat >"$tmpdir/phi.lang" <<'LANG'
fn choose(flag: bool) -> i32 {
    if flag {
        7
    } else {
        9
    }
}
fn main() -> i32 {
    let a: bool = true;
    return choose(a);
}
LANG
cat >"$tmpdir/no_main.lang" <<'LANG'
fn helper() -> i32 { return 1; }
LANG
cat >"$tmpdir/main_param.lang" <<'LANG'
fn main(value: i32) -> i32 { return value; }
LANG
cat >"$tmpdir/divzero.lang" <<'LANG'
fn main() -> i32 { return 1 / 0; }
LANG
cat >"$tmpdir/overflow.lang" <<'LANG'
fn main() -> i32 { return 2147483647 + 1; }
LANG
cat >"$tmpdir/unused.lang" <<'LANG'
fn main() -> i32 { let unused: i32 = 1; 0 }
LANG
cat >"$tmpdir/neg.lang" <<'LANG'
fn main() -> i32 { let x: i32 = 5; return -x; }
LANG
cat >"$tmpdir/dup.lang" <<'LANG'
fn unused_helper(param: i32) -> i32 { 1 }
fn main() -> bool { true }
LANG

check "check valid" 0 "$langc" check "$tmpdir/good.lang"
check "check JSON valid" 0 "$langc" check "$tmpdir/good.lang" --diagnostic-format=json
check_grep "check JSON empty" '"diagnostics":\[\]' "$tmpdir/err"

check "check no main" 0 "$langc" check "$tmpdir/no_main.lang"
check "warning is not an error" 0 "$langc" check "$tmpdir/unused.lang"
check_grep "warning code" 'W0001' "$tmpdir/err"

check "build good" 0 "$langc" build "$tmpdir/good.lang" -o "$tmpdir/good"
check "run good" 5 "$tmpdir/good"
checks=$((checks + 1))
if readelf -h "$tmpdir/good" | grep -Eq 'Type:.*DYN'; then
    echo "PASS ELF is PIE"
else
    echo "FAIL ELF is PIE"
    failures=$((failures + 1))
fi
check "run command" 5 "$langc" run "$tmpdir/good.lang"
check "build negative" 0 "$langc" build "$tmpdir/neg.lang" -o "$tmpdir/neg"
check "run negative" 251 "$tmpdir/neg"
check "build unit" 0 "$langc" build "$tmpdir/unit.lang" -o "$tmpdir/unit"
check "run unit" 0 "$tmpdir/unit"
check "build factorial" 0 "$langc" build "$tmpdir/fact.lang" -o "$tmpdir/fact"
check "run factorial" 120 "$tmpdir/fact"
check "build phi" 0 "$langc" build "$tmpdir/phi.lang" -o "$tmpdir/phi"
check "run phi" 7 "$tmpdir/phi"

check "emit IR no main" 0 "$langc" build "$tmpdir/no_main.lang" --emit=llvm-ir -o "$tmpdir/no_main.ll"
check_grep "IR has helper" 'define i32 @langc_fn_helper' "$tmpdir/no_main.ll"
checks=$((checks + 1))
if grep -Eq 'define i32 @main' "$tmpdir/no_main.ll"; then
    echo "FAIL IR has no C main"
    failures=$((failures + 1))
else
    echo "PASS IR has no C main"
fi
check "emit IR phi" 0 "$langc" build "$tmpdir/phi.lang" --emit=llvm-ir -o "$tmpdir/phi.ll"
check_grep "IR has phi" 'phi i32' "$tmpdir/phi.ll"
check "build with backend" 0 "$langc" build "$tmpdir/good.lang" --backend=llvm -o "$tmpdir/backend"

check "build no main" 1 "$langc" build "$tmpdir/no_main.lang"
check_grep "no main E0604" 'E0604' "$tmpdir/err"
check "run no main" 1 "$langc" run "$tmpdir/no_main.lang"
check "main params rejected" 1 "$langc" build "$tmpdir/main_param.lang"
check_grep "main params E0604" 'must not take parameters' "$tmpdir/err"
check "JSON E0604" 1 "$langc" build "$tmpdir/no_main.lang" --diagnostic-format=json
check_grep "JSON E0604 code" '"code":"E0604"' "$tmpdir/err"
check "duplicate JSON is one object" 1 "$langc" build "$tmpdir/dup.lang" --diagnostic-format=json
checks=$((checks + 1))
if [ "$(wc -l < "$tmpdir/err")" -eq 1 ] && grep -q 'W0001' "$tmpdir/err" && grep -q 'E0604' "$tmpdir/err"; then
    echo "PASS duplicate JSON single object"
else
    echo "FAIL duplicate JSON single object"
    failures=$((failures + 1))
fi
check "duplicate human warning once" 1 "$langc" build "$tmpdir/dup.lang"
checks=$((checks + 1))
if [ "$(grep -c 'W0001' "$tmpdir/err")" -eq 1 ]; then
    echo "PASS duplicate human warning once"
else
    echo "FAIL duplicate human warning once"
    failures=$((failures + 1))
fi
check "large timeout accepted" 5 "$langc" run "$tmpdir/good.lang" --timeout=86401
check "missing -o path" 2 "$langc" build "$tmpdir/good.lang" -o
check_grep "missing -o message" 'requires a path' "$tmpdir/err"

check "divide by zero traps" 132 "$langc" run "$tmpdir/divzero.lang"
check "overflow traps" 132 "$langc" run "$tmpdir/overflow.lang"
check_grep "trap signal report" 'terminated by signal' "$tmpdir/err"

check "default output" 0 bash -c "cd '$tmpdir' && '$langc' build good.lang"
check "default a.out" 5 "$tmpdir/a.out"
check "unknown emit" 2 "$langc" build "$tmpdir/good.lang" --emit=object
check "native backend" 0 "$langc" build "$tmpdir/good.lang" --backend=native -o "$tmpdir/native"
check "native backend runs" 5 "$tmpdir/native"
check "run output option" 2 "$langc" run "$tmpdir/good.lang" -o "$tmpdir/x"
check "check emit option" 2 "$langc" check "$tmpdir/good.lang" --emit=exe
check "timeout on check" 2 "$langc" check "$tmpdir/good.lang" --timeout=1
check "timeout invalid" 2 "$langc" run "$tmpdir/good.lang" --timeout=zero
check "run timeout" 124 "$langc" run "$root/tests/m4/timeout.lang" --timeout=1
check_grep "timeout E0801" 'E0801' "$tmpdir/err"
check "JSON timeout" 124 "$langc" run "$root/tests/m4/timeout.lang" --timeout=1 --diagnostic-format=json
check_grep "JSON timeout E0801" '"code":"E0801"' "$tmpdir/err"
checks=$((checks + 1))
if python3 -c 'import json,sys; json.load(open(sys.argv[1]))' "$tmpdir/err"; then
    echo "PASS JSON timeout parses"
else
    echo "FAIL JSON timeout parses"
    failures=$((failures + 1))
fi
check "max timeout accepted" 5 "$langc" run "$tmpdir/good.lang" --timeout=9223372036854775807
check "JSON signal" 132 "$langc" run "$tmpdir/overflow.lang" --diagnostic-format=json
check_grep "JSON signal E0801" '"code":"E0801"' "$tmpdir/err"

echo "M4 contract checks: $checks, failures: $failures"
exit "$failures"

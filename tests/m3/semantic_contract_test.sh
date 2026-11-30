#!/usr/bin/env bash
set -euo pipefail

langc="$1"
tmp_root="${PWD}/.tmp"
mkdir -p "$tmp_root"
tmpdir="$(mktemp -d "$tmp_root/langc-m3.XXXXXX")"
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
        cat "$tmpdir/err"
        failures=$((failures + 1))
        return 1
    fi
    echo "PASS $name"
}

expect_warning() {
    checks=$((checks + 1))
    local name="$1"
    local code="$2"
    local file="$3"
    set +e
    "$langc" check "$file" >"$tmpdir/out" 2>"$tmpdir/err"
    local actual=$?
    set -e
    if [ "$actual" -ne 0 ] || ! grep -q "$code" "$tmpdir/err"; then
        echo "FAIL $name: expected rc=0 and $code"
        cat "$tmpdir/err"
        failures=$((failures + 1))
        return 1
    fi
    echo "PASS $name"
}

expect_code() {
    checks=$((checks + 1))
    local name="$1"
    local code="$2"
    local file="$3"
    set +e
    "$langc" check "$file" >"$tmpdir/out" 2>"$tmpdir/err"
    local actual=$?
    set -e
    if [ "$actual" -ne 1 ] || ! grep -q "$code" "$tmpdir/err"; then
        echo "FAIL $name: expected rc=1 and $code"
        cat "$tmpdir/err"
        failures=$((failures + 1))
        return 1
    fi
    echo "PASS $name"
}

cat >"$tmpdir/valid.lang" <<'EOF'
fn add(a: i32, b: i32) -> i32 { a + b }
fn main() -> i32 { add(20, 22) }
EOF
check "valid semantics" 0 "$langc" check "$tmpdir/valid.lang"

cat >"$tmpdir/if.lang" <<'EOF'
fn main(flag: bool) -> i32 { if flag { return 1; } else { 2 } }
EOF
check "if never branch" 0 "$langc" check "$tmpdir/if.lang"

cat >"$tmpdir/min.lang" <<'EOF'
fn main() -> i32 { -2147483648 }
EOF
check "minimum i32 literal" 0 "$langc" check "$tmpdir/min.lang"

cat >"$tmpdir/min_nested.lang" <<'EOF'
fn main() -> i32 { -(-2147483648) }
EOF
check "nested minimum literal" 0 "$langc" check "$tmpdir/min_nested.lang"

cat >"$tmpdir/min_nested_space.lang" <<'EOF'
fn main() -> i32 { - -2147483648 }
EOF
check "nested minimum literal with space" 0 "$langc" check "$tmpdir/min_nested_space.lang"

cat >"$tmpdir/mismatch.lang" <<'EOF'
fn main() -> i32 { true }
EOF
expect_code "return type mismatch" E0301 "$tmpdir/mismatch.lang"

cat >"$tmpdir/unknown.lang" <<'EOF'
fn main() -> i32 { missing }
EOF
expect_code "unknown name" E0201 "$tmpdir/unknown.lang"

cat >"$tmpdir/duplicate.lang" <<'EOF'
fn f() -> i32 { 1 }
fn f() -> i32 { 2 }
fn main() -> i32 { f() }
EOF
expect_code "duplicate function" E0202 "$tmpdir/duplicate.lang"

cat >"$tmpdir/duplicate_local.lang" <<'EOF'
fn main() -> i32 { let x: i32 = 1; let x: i32 = 2; x }
EOF
expect_code "duplicate local" E0202 "$tmpdir/duplicate_local.lang"

cat >"$tmpdir/arity.lang" <<'EOF'
fn add(a: i32, b: i32) -> i32 { a + b }
fn main() -> i32 { add(1) }
EOF
expect_code "wrong arity" E0301 "$tmpdir/arity.lang"

cat >"$tmpdir/if_mismatch.lang" <<'EOF'
fn main(flag: bool) -> i32 { if flag { 1 } else { true } }
EOF
expect_code "if branch mismatch" E0301 "$tmpdir/if_mismatch.lang"

cat >"$tmpdir/unsupported.lang" <<'EOF'
fn main() -> unit { while true { } }
EOF
expect_code "frontend unsupported feature" E0701 "$tmpdir/unsupported.lang"

cat >"$tmpdir/unit_local.lang" <<'EOF'
fn main() -> i32 { let x = (); 0 }
EOF
expect_code "unit local rejected" E0701 "$tmpdir/unit_local.lang"

cat >"$tmpdir/unit_annotation.lang" <<'EOF'
fn main() -> i32 { let x: unit = (); 0 }
EOF
checks=$((checks + 1))
set +e
"$langc" check "$tmpdir/unit_annotation.lang" >"$tmpdir/out" 2>"$tmpdir/err"
unit_annotation_rc=$?
set -e
if [ "$unit_annotation_rc" -ne 1 ] || ! grep -q "E0701" "$tmpdir/err" ||
    grep -q "unit parameters" "$tmpdir/err"; then
    echo "FAIL unit local annotation message"
    cat "$tmpdir/err"
    failures=$((failures + 1))
else
    echo "PASS unit local annotation message"
fi

cat >"$tmpdir/nonunit_call.lang" <<'EOF'
fn f() -> i32 { 7 }
fn main() -> i32 { f(); 0 }
EOF
expect_code "non-unit call statement rejected" E0701 "$tmpdir/nonunit_call.lang"

cat >"$tmpdir/literal_range.lang" <<'EOF'
fn main() -> i64 { return 9223372036854775809i64; }
EOF
expect_code "literal range uses E0002" E0002 "$tmpdir/literal_range.lang"

cat >"$tmpdir/shadow_call.lang" <<'EOF'
fn f() -> i32 { 7 }
fn main() -> i32 { let f: i32 = 1; f() }
EOF
expect_code "local call shadow rejected" E0701 "$tmpdir/shadow_call.lang"

cat >"$tmpdir/function_item.lang" <<'EOF'
fn f() -> i32 { 1 }
fn main() -> i32 { f }
EOF
expect_code "function item rejected" E0701 "$tmpdir/function_item.lang"

cat >"$tmpdir/unused.lang" <<'EOF'
fn main() -> i32 { let unused: i32 = 1; 0 }
EOF
expect_warning "unused local W0001" W0001 "$tmpdir/unused.lang"

cat >"$tmpdir/underscore.lang" <<'EOF'
fn main() -> i32 { let _unused: i32 = 1; 0 }
EOF
check "underscore local exempt" 0 "$langc" check "$tmpdir/underscore.lang"
if grep -q 'W0001' "$tmpdir/err"; then
    echo "FAIL underscore local warned"
    cat "$tmpdir/err"
    failures=$((failures + 1))
fi

cat >"$tmpdir/json.lang" <<'EOF'
fn main() -> i32 { true }
EOF
check "json semantic error" 1 "$langc" check --diagnostic-format=json "$tmpdir/json.lang"
if ! grep -q '"code":"E0301"' "$tmpdir/err"; then
    echo "FAIL json code shape"
    cat "$tmpdir/err"
    failures=$((failures + 1))
fi

check "check help" 0 "$langc" check --help
check "build after sema" 0 "$langc" build "$tmpdir/valid.lang" -o "$tmpdir/valid"
check "run after sema" 42 "$langc" run "$tmpdir/valid.lang"

echo "M3 contract checks: $checks, failures: $failures"
exit "$failures"

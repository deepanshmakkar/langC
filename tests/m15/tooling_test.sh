#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"
langc="${LANGC:-$root/build/debug/langc}"
tmp="$root/.tmp/m15-tooling"
rm -rf "$tmp"
mkdir -p "$tmp"

fixture="$tmp/tests.lang"
cat > "$fixture" <<'EOF'
// leading comment
#[test]
fn alpha() -> unit {
  return; // trailing comment
}

#[test]
fn beta() -> unit {
  return;
}
EOF

cp "$fixture" "$tmp/second.lang"
sed -i 's/fn beta/fn gamma/' "$tmp/second.lang"
cp "$fixture" "$tmp/before.lang"
"$langc" fmt --check "$tmp/before.lang" && status=0 || status=$?
[[ $status -eq 1 ]]

"$langc" fmt "$tmp/before.lang" "$tmp/second.lang"
cp "$tmp/before.lang" "$tmp/formatted-once.lang"
"$langc" fmt --check "$tmp/before.lang" "$tmp/second.lang"
"$langc" fmt "$tmp/before.lang"
cmp "$tmp/formatted-once.lang" "$tmp/before.lang"

grep -q '^    return;  // trailing comment$' "$tmp/before.lang"
grep -q '^// leading comment$' "$tmp/before.lang"

"$langc" build "$tmp/before.lang" --backend=native --emit=asm -o "$tmp/without-g.s"
if grep -q '^\.file ' "$tmp/without-g.s"; then
    echo 'FAIL -g was ignored'
    exit 1
fi

"$langc" build "$tmp/before.lang" --backend=native --emit=asm -o "$tmp/tests.s" -g
grep -q '^\.file 1 ' "$tmp/tests.s"
grep -q '^\s*\.loc 1 ' "$tmp/tests.s"
grep -q '^\s*\.cfi_startproc$' "$tmp/tests.s"
grep -q '^\s*\.cfi_def_cfa_register 6$' "$tmp/tests.s"
grep -q '^\s*\.cfi_endproc$' "$tmp/tests.s"

"$langc" build "$tmp/before.lang" --backend=native --emit=asm -o "$tmp/timed.s" --time-passes --dump-sched-dag 2> "$tmp/tooling.stderr"
grep -q '^total [0-9]* ms$' "$tmp/tooling.stderr"
grep -q '^dag ' "$tmp/tooling.stderr"

printf 'fn broken( -> unit {}\n' > "$tmp/broken.lang"
"$langc" fmt "$tmp/broken.lang" > "$tmp/broken.out" 2> "$tmp/broken.err" || status=$?
[[ ${status:-0} -eq 1 ]]
grep -q 'error' "$tmp/broken.err"

cat > "$tmp/wide.lang" <<'EOF'
fn wide() -> i32 { return alphaalphalphaalphalphaalphalphaalphalphaalphalphaalphalphaalphalphaalphalphaalph + betabetabetabetabetabetabetabetabetabetabetabetabetabetabetabetabetabeta; }
EOF
"$langc" fmt "$tmp/wide.lang"
cp "$tmp/wide.lang" "$tmp/wide-once.lang"
"$langc" fmt "$tmp/wide.lang"
cmp "$tmp/wide-once.lang" "$tmp/wide.lang"
awk 'length($0) > 100 { exit 1 }' "$tmp/wide.lang"
[[ $(wc -l < "$tmp/wide.lang") -gt 1 ]]

"$langc" test "$tmp/before.lang" --backend=native > "$tmp/tests.out"
grep -q '^PASS alpha ' "$tmp/tests.out"
grep -q '^PASS beta ' "$tmp/tests.out"
grep -q '^tests: 2, failures: 0$' "$tmp/tests.out"

trap_fixture="$tmp/trap.lang"
cat > "$trap_fixture" <<'EOF'
#[test]
fn alpha() -> unit {
  return;
}

#[test]
fn boom() -> unit {
  let x: i32 = 2147483647;
  let y: i32 = 1;
  let z: i32 = x + y;
  return;
}

#[test]
fn zeta() -> unit {
  return;
}
EOF

"$langc" test "$trap_fixture" --backend=native > "$tmp/trap.out" || status=$?
[[ ${status:-1} -eq 1 ]]
grep -q '^PASS alpha ' "$tmp/trap.out"
grep -q '^FAIL boom ' "$tmp/trap.out"
grep -q '^PASS zeta ' "$tmp/trap.out"
grep -q '^tests: 3, failures: 1$' "$tmp/trap.out"

printf '#[test] fn t(x: i32) -> unit { return; }\nfn main()->i32{return 0;}\n' > "$tmp/bad-test.lang"
"$langc" check "$tmp/bad-test.lang" > "$tmp/bad-test.out" 2>&1 || status=$?
[[ ${status:-0} -eq 1 ]]
grep -Eq 'E0701|E0101' "$tmp/bad-test.out"

"$langc" fmt --check --bad > "$tmp/invalid.out" 2>&1 && status=0 || status=$?
[[ $status -eq 2 ]]
"$langc" -g check "$fixture" > "$tmp/invalid-g.out" 2>&1 && status=0 || status=$?
[[ $status -eq 2 ]]
"$langc" --dump-sched-dag check "$fixture" > "$tmp/invalid-dag.out" 2>&1 && status=0 || status=$?
[[ $status -eq 2 ]]
"$langc" test "$fixture" > "$tmp/invalid-test.out" 2>&1 && status=0 || status=$?
[[ $status -eq 2 ]]

echo "M15 tooling checks: PASS"

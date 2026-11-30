#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
langc="${LANGC:-$root/build/debug/langc}"
tmp="$root/.tmp/m16-bench"
rm -rf "$tmp"; mkdir -p "$tmp"
fixture="$tmp/prog.lang"
cat > "$fixture" <<'EOF'
fn main() -> i32 {
  let a: i32 = 1;
  let b: i32 = 2;
  return a + b;
}
EOF
echo "benchmark: 5 runs"
for i in 1 2 3 4 5; do
  /usr/bin/time -f "run $i: %e s" "$langc" build "$fixture" --backend=native -o "$tmp/out$i" 2>&1 | tail -1
done
echo "benchmark done"
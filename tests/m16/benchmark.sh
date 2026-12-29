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
  start=$(date +%s%N)
  "$langc" build "$fixture" --backend=native -o "$tmp/out$i" >/dev/null 2>&1
  end=$(date +%s%N)
  echo "run $i: $(( (end-start)/1000000 )) ms"
done
echo "benchmark done"
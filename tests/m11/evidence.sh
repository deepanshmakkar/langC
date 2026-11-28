#!/usr/bin/env bash
set -euo pipefail

config="${1:-debug}"
case "$config" in
    debug|release|asan|ubsan|asan-ubsan) ;;
    *) echo "usage: $0 debug|release|asan|ubsan|asan-ubsan" >&2; exit 2 ;;
esac
root="$(cd "$(dirname "$0")/../.." && pwd)"
langc="$root/build/$config/langc"
[ -x "$langc" ]
report="$root/reports/m11/evidence-$config.log"
: >"$report"
command_log() {
    printf '$' >>"$report"
    printf ' %q' "$@" >>"$report"
    printf '\n' >>"$report"
    "$@"
}
expected_command_log() {
    local expected="$1"
    shift
    printf '$' >>"$report"
    printf ' %q' "$@" >>"$report"
    printf '\n' >>"$report"
    set +e
    "$@"
    local actual=$?
    set -e
    [ "$actual" -eq "$expected" ]
    echo "EXIT=$actual" >>"$report"
}

echo "CONFIG=$config" >>"$report"
command_log "$langc" version >>"$report" 2>&1
command_log "${LANGC_CXX:-c++}" --version >>"$report" 2>&1
artifact="$root/reports/m11/evidence-$config"
command_log "$langc" build "$root/tests/m11/corpus/ok.lang" --backend=native -o "$artifact" >>"$report" 2>&1
expected_command_log 5 "$artifact" >>"$report" 2>&1
command_log "$langc" build "$root/tests/m11/corpus/ok.lang" --backend=native --emit=asm -o "$artifact.asm" >>"$report" 2>&1
command_log "$langc" build "$root/tests/m11/corpus/ok.lang" --backend=native --emit=machine-ir -o "$artifact.mir" >>"$report" 2>&1
command_log "${LANGC_CXX:-c++}" -x assembler-with-cpp -masm=intel -c "$artifact.asm" -o "$artifact.o" >>"$report" 2>&1
command_log readelf -h "$artifact.o" >>"$report" 2>&1
command_log readelf -l "$artifact.o" >>"$report" 2>&1
command_log readelf -r "$artifact.o" >>"$report" 2>&1
command_log readelf -d "$artifact" >>"$report" 2>&1
command_log readelf -Ws "$artifact" >>"$report" 2>&1
command_log nm "$artifact" >>"$report" 2>&1
command_log objdump -d "$artifact" >>"$report" 2>&1

tmpdir="$(mktemp -d "$root/.tmp/langc-m11-evidence.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT
printf 'fn value() -> i32 { return 5; }\n' >"$tmpdir/value.lang"
command_log "$langc" build "$tmpdir/value.lang" --backend=native --emit=asm -o "$tmpdir/value.s" >>"$report" 2>&1
command_log "${LANGC_CXX:-c++}" -shared -fPIC -x assembler-with-cpp -masm=intel "$tmpdir/value.s" -o "$tmpdir/value.so" >>"$report" 2>&1
command_log readelf -d "$tmpdir/value.so" >>"$report" 2>&1
if grep -q '\bmain\b' "$tmpdir/value.s"; then
    echo "non-executable assembly unexpectedly defines main" >>"$report"
    exit 1
fi
inventory="$root/reports/m11/descriptor-inventory-$config.tsv"
command_log "$root/build/$config/langc_machine_ir_tests" --inventory "$inventory" >>"$report" 2>&1
corpus_mir="$root/reports/m11/emitted-corpus-$config.mir"
: >"$corpus_mir"
for source in "$root"/tests/m4/corpus/*.lang "$root"/tests/m11/corpus/*.lang; do
    output="$tmpdir/$(basename "$source").mir"
    set +e
    "$langc" build "$source" --backend=native --emit=machine-ir -o "$output" >>"$report" 2>&1
    actual=$?
    set -e
    if [ "$actual" -eq 0 ]; then
        cat "$output" >>"$corpus_mir"
    else
        [ "$actual" -eq 2 ]
        echo "EXPECTED M12 REJECTION EXIT=$actual SOURCE=$source" >>"$report"
    fi
done
awk '
    NR == FNR { if (FNR > 1) known[$1] = 1; next }
    /^  [a-z]/ { name = $1; if (name == "return") name = "ret"; if (!known[name]) { print "unknown emitted opcode: " $0 > "/dev/stderr"; exit 1 } used[name] = 1 }
    END { if (NR == 0) exit 1; for (name in used) count++; print "emitted opcodes have descriptors: " count }' "$inventory" "$corpus_mir" >>"$report"
echo "PASS $config evidence" >>"$report"

#!/usr/bin/env bash
set -u

langc="$1"
tmp_root="${PWD}/.tmp"
mkdir -p "$tmp_root"
tmpdir="$(mktemp -d "$tmp_root/langc-m2-contract.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

failures=0
check() {
    if ! "$@"; then
        echo "FAIL: $*" >&2
        failures=$((failures + 1))
    fi
}

cat >"$tmpdir/valid.lang" <<'EOF'
fn main() -> i32 {
    let x: i32 = 1 + 2 * 3;
    return x;
}
EOF

cat >"$tmpdir/unsupported.lang" <<'EOF'
fn f() -> i32 {
    var x = 0;
    return 0;
}
EOF

cat >"$tmpdir/nonassoc.lang" <<'EOF'
fn f() -> bool {
    return true == false == true;
}
EOF

cat >"$tmpdir/exprstmt.lang" <<'EOF'
fn f() -> i32 {
    1;
    return 0;
}
EOF

"$langc" check "$tmpdir/valid.lang" >"$tmpdir/valid.out" 2>"$tmpdir/valid.err"
check test "$?" -eq 0
check test ! -s "$tmpdir/valid.err"

"$langc" check "$tmpdir/valid.lang" --diagnostic-format=json \
    >"$tmpdir/valid_json.out" 2>"$tmpdir/valid_json.err"
check test "$?" -eq 0
python3 - "$tmpdir/valid_json.err" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as stream:
    data = json.load(stream)
assert data["schema_version"] == 1
assert data["diagnostics"] == []
PY
check test "$?" -eq 0

"$langc" check "$tmpdir/unsupported.lang" >"$tmpdir/unsupported.out" \
    2>"$tmpdir/unsupported.err"
check test "$?" -eq 1
check grep -q 'E0701' "$tmpdir/unsupported.err"

"$langc" check "$tmpdir/exprstmt.lang" >"$tmpdir/exprstmt.out" 2>"$tmpdir/exprstmt.err"
check test "$?" -eq 1
check grep -q 'E0701' "$tmpdir/exprstmt.err"

"$langc" check "$tmpdir/nonassoc.lang" --diagnostic-format=json \
    >"$tmpdir/nonassoc.out" 2>"$tmpdir/nonassoc.err"
check test "$?" -eq 1
python3 - "$tmpdir/nonassoc.err" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as stream:
    data = json.load(stream)
assert data["schema_version"] == 1
assert any(item["code"] == "E0101" for item in data["diagnostics"])
assert all("primary_span" in item for item in data["diagnostics"])
PY
check test "$?" -eq 0

{
    printf 'fn f() -> i32 { '
    for _ in $(seq 1 150); do
        printf '@'
    done
    printf ' return 0; }\n'
} >"$tmpdir/cap.lang"

"$langc" check "$tmpdir/cap.lang" --diagnostic-format=json \
    >"$tmpdir/cap.out" 2>"$tmpdir/cap.err"
check test "$?" -eq 1
python3 - "$tmpdir/cap.err" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as stream:
    data = json.load(stream)
assert len(data["diagnostics"]) == 100
assert data["diagnostics"][-1]["code"] == "E0705"
PY
check test "$?" -eq 0

printf '\xff' >"$tmpdir/utf8.lang"
"$langc" check "$tmpdir/utf8.lang" >"$tmpdir/utf8.out" 2>"$tmpdir/utf8.err"
check test "$?" -eq 1
check grep -q 'E0001' "$tmpdir/utf8.err"

printf 'fn f() -> i32 { 0b102; return 0; }\n' >"$tmpdir/number.lang"
"$langc" check "$tmpdir/number.lang" >"$tmpdir/number.out" 2>"$tmpdir/number.err"
check test "$?" -eq 1
check grep -q 'E0002' "$tmpdir/number.err"

cat >"$tmpdir/empty_char.lang" <<'EOF'
fn f() -> i32 {
    return '';
}
EOF
"$langc" check "$tmpdir/empty_char.lang" >"$tmpdir/empty_char.out" \
    2>"$tmpdir/empty_char.err"
check test "$?" -eq 1
check grep -q 'E0003' "$tmpdir/empty_char.err"
check test "$(grep -c 'E0102' "$tmpdir/empty_char.err")" -eq 0

cat >"$tmpdir/else_if.lang" <<'EOF'
fn f() -> i32 {
    return if true { 1 } else if false { 2 } else { 3 };
}
EOF
"$langc" check "$tmpdir/else_if.lang" >"$tmpdir/else_if.out" 2>"$tmpdir/else_if.err"
check test "$?" -eq 1
check grep -q 'E0701' "$tmpdir/else_if.err"
check test "$(grep -c 'E0101' "$tmpdir/else_if.err")" -eq 0

cat >"$tmpdir/mut.lang" <<'EOF'
fn f() -> i32 {
    var x = 1;
    return x;
}
EOF
"$langc" check "$tmpdir/mut.lang" >"$tmpdir/mut.out" 2>"$tmpdir/mut.err"
check test "$?" -eq 1
check grep -q 'E0701' "$tmpdir/mut.err"

cat >"$tmpdir/trait.lang" <<'EOF'
trait Named {
    fn name() -> i32;
}
fn f() -> i32 {
    return 0;
}
EOF
"$langc" check "$tmpdir/trait.lang" >"$tmpdir/trait.out" 2>"$tmpdir/trait.err"
check test "$?" -eq 1
check grep -q 'E0701' "$tmpdir/trait.err"

mkdir -p "$tmpdir/mods"
cat >"$tmpdir/mods/defs.lang" <<'EOF'
module mods::defs;
pub struct Point {
    x: i32,
}
pub fn helper() -> i32 {
    return 0;
}
EOF
cat >"$tmpdir/cross_module.lang" <<'EOF'
module crate;
use mods::defs::helper;
fn main() -> i32 {
    let p: Point = Point { x: 7 };
    return p.x + helper();
}
EOF
"$langc" check --module-root="$tmpdir" "$tmpdir/cross_module.lang" \
    >"$tmpdir/cross_module.out" 2>"$tmpdir/cross_module.err"
check test "$?" -eq 1
check grep -q 'E0701' "$tmpdir/cross_module.err"

cat >"$tmpdir/shift.lang" <<'EOF'
fn f() -> i32 {
    return -"x";
}
EOF
"$langc" check "$tmpdir/shift.lang" >"$tmpdir/shift.out" 2>"$tmpdir/shift.err"
check test "$?" -eq 1
check grep -q 'E0701' "$tmpdir/shift.err"

printf 'fn main() -> i32 {\n\treturn \xC3\xA9;\n}\n' >"$tmpdir/non_ascii.lang"
"$langc" check "$tmpdir/non_ascii.lang" --diagnostic-format=json \
    >"$tmpdir/non_ascii.out" 2>"$tmpdir/non_ascii.err"
check test "$?" -eq 1
python3 - "$tmpdir/non_ascii.err" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as stream:
    data = json.load(stream)
errors = [item for item in data["diagnostics"] if item["code"] == "E0001"]
assert len(errors) == 1, errors
span = errors[0]["primary_span"]
assert span["byte_start"] == 27, span
assert span["byte_end"] == 29, span
assert span["start"]["column"] == 12, span
assert span["end"]["column"] == 13, span
PY
check test "$?" -eq 0

python3 - "$tmpdir/deep_unary.lang" "$tmpdir/deep_additive.lang" <<'PY'
import sys

with open(sys.argv[1], "w", encoding="utf-8") as stream:
    stream.write("fn f() -> i32 { return " + "-" * 100000 + "1; }\n")
with open(sys.argv[2], "w", encoding="utf-8") as stream:
    stream.write("fn f() -> i32 { return " + "1 + " * 100000 + "1; }\n")
PY
"$langc" check "$tmpdir/deep_unary.lang" >"$tmpdir/deep_unary.out" \
    2>"$tmpdir/deep_unary.err"
check test "$?" -eq 0
check test ! -s "$tmpdir/deep_unary.err"
"$langc" check "$tmpdir/deep_additive.lang" >"$tmpdir/deep_additive.out" \
    2>"$tmpdir/deep_additive.err"
check test "$?" -eq 0
check test ! -s "$tmpdir/deep_additive.err"

python3 - "$tmpdir/tokens.lang" <<'PY'
import sys

with open(sys.argv[1], "w", encoding="utf-8") as stream:
    stream.write("fn f() -> i32 { ")
    stream.write("0 " * 1000001)
    stream.write("return 0; }")
PY
"$langc" check "$tmpdir/tokens.lang" >"$tmpdir/tokens.out" 2>"$tmpdir/tokens.err"
check test "$?" -eq 1
check grep -q 'E0704' "$tmpdir/tokens.err"

truncate -s 16777217 "$tmpdir/oversize.lang"
"$langc" check "$tmpdir/oversize.lang" >"$tmpdir/oversize.out" \
    2>"$tmpdir/oversize.err"
check test "$?" -eq 1
check grep -q 'E0704' "$tmpdir/oversize.err"

"$langc" check "$tmpdir/missing.lang" >"$tmpdir/missing.out" 2>"$tmpdir/missing.err"
check test "$?" -eq 2
check grep -q 'cannot read' "$tmpdir/missing.err"

"$langc" check >"$tmpdir/nofile.out" 2>"$tmpdir/nofile.err"
check test "$?" -eq 2

"$langc" check "$tmpdir/valid.lang" --diagnostic-format=xml \
    >"$tmpdir/format.out" 2>"$tmpdir/format.err"
check test "$?" -eq 2

"$langc" build >"$tmpdir/build.out" 2>"$tmpdir/build.err"
check test "$?" -eq 2
check grep -q 'requires an input file' "$tmpdir/build.err"

"$langc" run >"$tmpdir/run.out" 2>"$tmpdir/run.err"
check test "$?" -eq 2
check grep -q 'requires an input file' "$tmpdir/run.err"

python3 - "$langc" "$tmpdir" <<'PY'
import json
import subprocess
import sys
from pathlib import Path

langc = sys.argv[1]
root = Path(sys.argv[2])


def run(name, source):
    path = root / f"boundary_{name}.lang"
    path.write_text(source, encoding="utf-8")
    completed = subprocess.run(
        [langc, "check", str(path), "--diagnostic-format=json"],
        capture_output=True,
        text=True,
        check=False,
    )
    data = json.loads(completed.stderr) if completed.stderr.strip() else {"diagnostics": []}
    return completed.returncode, [item["code"] for item in data["diagnostics"]]


bad_chars = ["'a b'", "'12'", "'éa'", "'ab'", "''"]
for index, literal in enumerate(bad_chars):
    status, codes = run(f"char{index}", f"fn f() -> i32 {{ return {literal}; }}\n")
    assert status == 1, (literal, status, codes)
    assert codes.count("E0003") == 1, (literal, codes)
    assert "E0102" not in codes and "E0701" not in codes, (literal, codes)

status, codes = run("char_valid", "fn f() -> i32 { return 'a'; }\n")
assert status == 1 and codes == ["E0701"], codes
status, codes = run("string_invalid", 'fn f() -> i32 { return "\\\'"; }\n')
assert status == 1 and codes == ["E0003"], codes
status, codes = run("string_backslash", 'fn f() -> i32 { return "\\\\"; }\n')
assert status == 1 and codes == ["E0701"], codes
status, codes = run("string_quote", 'fn f() -> i32 { return "\\\""; }\n')
assert status == 1 and codes == ["E0701"], codes
status, codes = run("char_quote", "fn f() -> i32 { return '\\''; }\n")
assert status == 1 and codes == ["E0701"], codes

for name, expression, expected in [
    ("array", "[1, 2]", "array literals"),
    ("struct", "p { x: 1 }", "struct literals"),
    ("path", "a::b", "path expressions"),
]:
    status, codes = run(name, f"fn f() -> i32 {{ return {expression}; }}\n")
    assert status == 1 and codes == ["E0701"], (name, codes)
    assert expected

status, codes = run("else_if", "fn f() -> i32 { return if true { 1 } else if false { 2 } else { 3 }; }\n")
assert status == 1 and codes == ["E0701"], codes

for count, ordinary, cap in [(99, 99, False), (100, 100, False), (101, 99, True)]:
    source = "fn f() -> i32 { " + "@" * count + " return 0; }\n"
    status, codes = run(f"cap{count}", source)
    assert status == 1 and len(codes) == (ordinary + (1 if cap else 0)), (count, codes)
    assert codes.count("E0705") == (1 if cap else 0), (count, codes)
    if cap:
        assert codes[-1] == "E0705", codes

def block_source(count):
    return "fn f() -> i32 { " + "{ " * count + "1" + " }" * count + " }\n"


def paren_source(count):
    return "fn f() -> i32 { return " + "(" * count + "0" + ")" * count + "; }\n"


def call_source(count):
    return "fn f(_x: i32) -> i32 { return " + "f(" * count + "1" + ")" * count + "; }\n"


def let_source(count):
    return "fn f() -> i32 { let x = " + "{ " * count + "0" + " }" * count + "; return x; }\n"


def return_source(count):
    return "fn f() -> i32 { return " + "{ " * count + "0" + " }" * count + "; }\n"


def if_source(count):
    expression = "0"
    for _ in range(count):
        expression = "if true { " + expression + " } else { 0 }"
    return "fn f() -> i32 { return " + expression + "; }\n"


for label, source_for in [
    ("blocks", block_source),
    ("paren", paren_source),
    ("call", call_source),
    ("let", let_source),
    ("return", return_source),
    ("if", if_source),
]:
    for count in (256, 512, 513, 600):
        status, codes = run(f"{label}{count}", source_for(count))
        if count <= 512:
            assert status == 0 and codes == [], (label, count, status, codes)
        else:
            assert status == 1 and codes == ["E0103"], (label, count, status, codes)
PY
check test "$?" -eq 0

if [ "$failures" -ne 0 ]; then
    echo "$failures M2 contract check(s) failed" >&2
    exit 1
fi
echo "M2 contract checks passed"

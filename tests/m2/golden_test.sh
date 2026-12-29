#!/usr/bin/env bash
set -u

langc="$1"
root="$(cd "$(dirname "$0")/../.." && pwd)"
tmp_root="${PWD}/.tmp"
mkdir -p "$tmp_root"
tmpdir="$(mktemp -d "$tmp_root/langc-m2-golden.XXXXXX")"
trap 'rm -rf "$tmpdir"' EXIT

failures=0

for source in "$root"/tests/golden/positive/*.lang; do
    name="$(basename "$source")"
    if ! "$langc" check "$source" >"$tmpdir/$name.out" 2>"$tmpdir/$name.err"; then
        echo "FAIL: positive golden $name" >&2
        failures=$((failures + 1))
    fi
    if [ -s "$tmpdir/$name.err" ]; then
        echo "FAIL: positive golden $name has diagnostics" >&2
        failures=$((failures + 1))
    fi
done

while read -r source expected; do
    name="$(basename "$source")"
    "$langc" check "$root/tests/golden/negative/$source" \
        >"$tmpdir/$name.out" 2>"$tmpdir/$name.err"
    status=$?
    if [ "$status" -ne 1 ]; then
        echo "FAIL: negative golden $name exit $status, expected 1" >&2
        failures=$((failures + 1))
    fi
    if ! grep -q "$expected" "$tmpdir/$name.err"; then
        echo "FAIL: negative golden $name missing $expected" >&2
        failures=$((failures + 1))
    fi
done <<'EOF'
unsupported_loop.lang E0701
break_outside_loop.lang E0503
continue_outside_loop.lang E0503
nonassoc.lang E0101
unterminated_comment.lang E0102
missing_brace.lang E0101
unsupported_float.lang E0701
empty_char.lang E0003
else_if.lang E0701
var_binding.lang E0701
trait_decl.lang E0701
unknown_field.lang E0201
duplicate_variant.lang E0202
nonexhaustive_match.lang E0501
duplicate_pattern.lang E0502
bad_payload.lang E0201
field_type_mismatch.lang E0301
aggregate_param.lang E0701
immutable_field.lang E0409
duplicate_field_init.lang E0202
nonunit_arm.lang E0701
duplicate_integer_pattern.lang E0502
pattern_scrutinee_mismatch.lang E0504
field_on_scalar.lang E0301
struct_literal_mismatch.lang E0301
shift.lang E0701
EOF

if [ "$failures" -ne 0 ]; then
    echo "$failures M2 golden check(s) failed" >&2
    exit 1
fi
echo "M2 golden checks passed"

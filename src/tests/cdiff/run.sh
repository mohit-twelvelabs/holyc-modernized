#!/usr/bin/env bash
# Differential tests: every *.c here is built by the system C compiler
# and by hcc (AOT, -jit and -O). Each hcc build must print exactly what
# the C build prints and exit with the same code.
#
#   ./src/tests/cdiff/run.sh [file.c ...]      (HCC=, CC= override)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HCC="${HCC:-$ROOT/hcc}"
CC="${CC:-cc}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# Hermetic like ../run.sh: libtos from this tree, never an installed one
PREFIX="$ROOT/build/test-prefix"
mkdir -p "$PREFIX/include" "$PREFIX/lib" "$ROOT/build/test-lib"
cp "$ROOT/src/holyc-lib/tos.HH" "$PREFIX/include/tos.HH"
mkdir -p "$PREFIX/include/hcc-c"
cp -R "$ROOT"/src/holyc-lib/c/. "$PREFIX/include/hcc-c/"
if ! (cd "$ROOT/build/test-lib" &&
      "$HCC" -fPIC -lib tos --install-dir="$PREFIX" \
             "$ROOT/src/holyc-lib/all.HC") >"$TMP/libtos.log" 2>&1; then
    echo "error: failed to build libtos" >&2; cat "$TMP/libtos.log" >&2; exit 1
fi
HCC_FLAGS="--install-dir=$PREFIX"

files=("$@")
if [ ${#files[@]} -eq 0 ]; then files=("$HERE"/*.c); fi

pass=0; fail=0; failed=()
for src in "${files[@]}"; do
    name="$(basename "$src" .c)"
    if ! "$CC" -w -Wno-parentheses -include stdio.h -include stdlib.h -include string.h \
            "$src" -o "$TMP/$name.ref" 2>"$TMP/$name.ccerr"; then
        echo "FAIL $name: the reference C compiler rejects it"; cat "$TMP/$name.ccerr"
        fail=$((fail+1)); failed+=("$name")
        continue
    fi
    "$TMP/$name.ref" >"$TMP/$name.want" 2>/dev/null; want_rc=$?

    ok=1
    for mode in aot jit O; do
        got="$TMP/$name.$mode"
        case $mode in
            aot) "$HCC" $HCC_FLAGS "$src" -o "$TMP/$name.bin" 2>"$got.err" &&
                   "$TMP/$name.bin" >"$got" 2>/dev/null; rc=$? ;;
            jit) "$HCC" $HCC_FLAGS -jit "$src" >"$got" 2>"$got.err"; rc=$? ;;
            O)   "$HCC" $HCC_FLAGS -O "$src" -o "$TMP/$name.obin" 2>"$got.err" &&
                   "$TMP/$name.obin" >"$got" 2>/dev/null; rc=$? ;;
        esac
        if [ ! -f "$got" ] || ! diff -q "$TMP/$name.want" "$got" >/dev/null ||
           [ "$rc" -ne "$want_rc" ]; then
            ok=0
            echo "FAIL $name [$mode] exit $rc, want $want_rc"
            head -5 "$got.err" 2>/dev/null
            [ -f "$got" ] && diff "$TMP/$name.want" "$got" | head -10
        fi
    done
    if [ $ok -eq 1 ]; then pass=$((pass+1)); else fail=$((fail+1)); failed+=("$name"); fi
done

echo "cdiff: $pass passed, $fail failed ${failed[*]:-}"
[ $fail -eq 0 ]

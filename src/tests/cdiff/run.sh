#!/usr/bin/env bash
# Differential tests: every *.c here is built by the system C compiler
# and by hcc (AOT, -jit and -O). Each hcc build must print exactly what
# the C build prints and exit with the same code, and its -c object
# (main renamed) must define no main of hcc's own.
#
# A test with a file of the same name in parts/ is a two-unit program:
# the part is built by hcc -c alone and linked with the test's main
# built by the C compiler, which checks hcc's objects against cc's.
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
    part="$HERE/parts/$name.c"
    if [ -f "$part" ]; then
        if ! "$CC" -w "$src" "$part" -o "$TMP/$name.ref" 2>"$TMP/$name.ccerr"; then
            echo "FAIL $name: the reference C compiler rejects it"; cat "$TMP/$name.ccerr"
            fail=$((fail+1)); failed+=("$name"); continue
        fi
        "$TMP/$name.ref" >"$TMP/$name.want" 2>/dev/null; want_rc=$?
        got="$TMP/$name.part"; rc=1
        if "$HCC" $HCC_FLAGS -c "$part" -o "$TMP/$name.part.o" 2>"$got.err" &&
           "$CC" -w "$src" "$TMP/$name.part.o" -o "$TMP/$name.pbin" 2>>"$got.err"; then
            "$TMP/$name.pbin" >"$got" 2>/dev/null; rc=$?
        fi
        if [ ! -f "$got" ] || ! diff -q "$TMP/$name.want" "$got" >/dev/null ||
           [ "$rc" -ne "$want_rc" ]; then
            echo "FAIL $name [part] exit $rc, want $want_rc"; head -5 "$got.err"
            fail=$((fail+1)); failed+=("$name")
        else
            pass=$((pass+1))
        fi
        continue
    fi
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
    # C has no code outside functions: with its main renamed, the file's
    # object must hold no main either. One there means a global's value
    # became code run from an entry point hcc made up, which collides
    # with the real main when the object is linked into a program.
    # (under its own name: a test may include itself)
    mkdir -p "$TMP/obj"
    perl -pe 's/\bmain\(/cdiff_entry(/' "$src" >"$TMP/obj/$name.c"
    if ! "$HCC" $HCC_FLAGS -c "$TMP/obj/$name.c" -o "$TMP/$name.o" \
            2>"$TMP/$name.obj.err"; then
        ok=0; echo "FAIL $name [obj] -c failed"; head -5 "$TMP/$name.obj.err"
    elif nm "$TMP/$name.o" | grep -qE ' T _?main$'; then
        ok=0; echo "FAIL $name [obj] the object defines main"
    fi
    if [ $ok -eq 1 ]; then pass=$((pass+1)); else fail=$((fail+1)); failed+=("$name"); fi
done

echo "cdiff: $pass passed, $fail failed ${failed[*]:-}"
[ $fail -eq 0 ]

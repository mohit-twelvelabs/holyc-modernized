#!/usr/bin/env bash
# Baptize's oracle: a C program and its HolyC conversion must agree.
#
# For every cdiff case and every c-testsuite test hcc itself passes,
# `hcc -baptize x.c` makes x.HC, and x.HC must print what the C program
# prints (cc's output for cdiff, the .expected file for the corpus) and
# exit with its status, under -jit, AOT and -O.
#
# Fails on a failure outside known-failures.txt; reports, without
# failing, a known failure that now passes.
#
#   ./src/tests/baptize/run.sh [-v] [path/to/x.c ...]   (HCC=, CC= override)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HCC="${HCC:-$ROOT/hcc}"
CC="${CC:-cc}"
VERBOSE=0
[ "${1:-}" = "-v" ] && { VERBOSE=1; shift; }

PREFIX="$ROOT/build/test-prefix"
mkdir -p "$PREFIX/include/hcc-c" "$PREFIX/lib" "$ROOT/build/test-lib"
cp "$ROOT/src/holyc-lib/tos.HH" "$PREFIX/include/tos.HH"
cp -R "$ROOT"/src/holyc-lib/c/. "$PREFIX/include/hcc-c/"
(cd "$ROOT/build/test-lib" &&
 "$HCC" -fPIC -lib tos --install-dir="$PREFIX" "$ROOT/src/holyc-lib/all.HC") \
    >/dev/null 2>&1 || { echo "error: failed to build libtos" >&2; exit 1; }
H="$HCC --install-dir=$PREFIX"

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
run5() { perl -e 'alarm 20; exec @ARGV' "$@"; }
# tinyexpr's smoke test prints how long each group took
mask() { sed -E 's/[0-9]+ms$/Nms/'; }

CORPUS="$ROOT/build/corpus/c-testsuite/tests/single-exec"
srcs=()
for a in "$@"; do srcs+=("$(cd "$(dirname "$a")" && pwd)/$(basename "$a")"); done
if [ ${#srcs[@]} -eq 0 ]; then
    for f in "$ROOT"/src/tests/cdiff/*.c "$HERE"/cases/*.c; do
        # a two-unit cdiff test: its main alone is not a program
        [ -f "$ROOT/src/tests/cdiff/parts/$(basename "$f")" ] && continue
        srcs+=("$f")
    done
    if [ -d "$CORPUS" ]; then
        for f in "$CORPUS"/*.c; do
            n="$(basename "$f" .c)"
            grep -qx "$n" "$ROOT/src/tests/corpus/known-failures.txt" && continue
            srcs+=("$f")
        done
    else
        echo "note: corpus not fetched (run ./src/tests/corpus/run.sh once)"
    fi
fi

pass=0; fail=0; regress=(); fixed=()
# The libraries of libs-test, through Ark: each package's C made one
# file, baptized, and that HolyC judged against cc (AOT, -O, -jit)
if [ $# -eq 0 ]; then
    . "$ROOT/src/tests/ark-env.sh"
    for n in $(ark_covenants); do
        known=0; grep -qx "$n" "$HERE/known-failures.txt" 2>/dev/null && known=1
        if "$ARK" baptize --judge "$n" > "$TMP/ark.out" 2>&1; then
            pass=$((pass+1)); [ $known -eq 1 ] && fixed+=("$n")
        else
            fail=$((fail+1))
            [ $known -eq 0 ] && regress+=("$n")
            if [ $VERBOSE -eq 1 ] || [ $known -eq 0 ]; then
                grep -m3 -A3 FAIL "$TMP/ark.out"
            fi
        fi
    done
fi

cd "$TMP"
for src in "${srcs[@]}"; do
    n="$(basename "$src" .c)"
    why=""
    # What the C program does
    if [ -f "$src.expected" ]; then
        cp "$src.expected" want; wrc=0
    else
        if ! "$CC" -w -Wno-parentheses -include stdio.h -include stdlib.h \
             -include string.h "$src" -o ref -lm 2>/dev/null; then
            # Not skipped: a run that tests nothing must not pass
            fail=$((fail+1)); regress+=("$n"); echo "FAIL $n: cc rejects it"
            continue
        fi
        run5 ./ref 2>/dev/null | mask > want; wrc=${PIPESTATUS[0]}
    fi
    # The HolyC keeps the C file's #include "..." lines
    inc="-I$(dirname "$src")"
    if ! $H -baptize "$src" -o "$n.HC" 2>err; then
        why="convert: $(head -c 200 err)"
    else
        # AOT first: a compile error and a crash of the program are
        # then told apart, which -jit (both in one process) cannot do
        for m in aot O jit; do
            case $m in
                aot|O)
                    flag=""; [ $m = O ] && flag="-O"
                    if ! $H $flag "$inc" "$n.HC" -o bin 2>err; then
                        why="$m compile: $(sed 's/\x1b\[[0-9;]*m//g' err | grep -m1 -E 'rror|ERROR' | head -c 160)"
                        break
                    fi
                    run5 ./bin 2>err | mask > got; rc=${PIPESTATUS[0]} ;;
                jit) run5 $H -jit "$inc" "$n.HC" 2>err | mask > got
                     rc=${PIPESTATUS[0]} ;;
            esac
            if [ $rc -ne $wrc ] || ! diff -q want got >/dev/null 2>&1; then
                if [ $rc -ne $wrc ]; then
                    why="$m run: exit $rc, want $wrc"
                else
                    why="$m run: output differs: $(diff want got | sed -n 2p | head -c 120)"
                fi
                break
            fi
        done
    fi
    known=0; grep -qx "$n" "$HERE/known-failures.txt" 2>/dev/null && known=1
    if [ -z "$why" ]; then
        pass=$((pass+1)); [ $known -eq 1 ] && fixed+=("$n")
    else
        fail=$((fail+1))
        [ $known -eq 0 ] && regress+=("$n")
        if [ $VERBOSE -eq 1 ] || [ $known -eq 0 ]; then echo "FAIL $n: $why"; fi
    fi
done

for n in "${fixed[@]+"${fixed[@]}"}"; do echo "now passes (drop from known-failures.txt): $n"; done
echo "baptize: $pass passed, $fail failed (each in -jit, AOT and -O)"
[ ${#regress[@]} -eq 0 ]

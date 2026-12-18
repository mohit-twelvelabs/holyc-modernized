#!/usr/bin/env bash
# c-testsuite (single-exec) through hcc in three modes: -jit, AOT and
# -O. A test passes only when all three print the expected output and
# exit 0. Fetched once, at a pinned commit, into build/corpus.
#
# Fails if a test outside known-failures.txt fails (a regression);
# reports, without failing, a known failure that now passes.
#
#   ./src/tests/corpus/run.sh [test-name ...]       (HCC= override)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HCC="${HCC:-$ROOT/hcc}"
REPO=https://github.com/c-testsuite/c-testsuite.git
PIN=5c7275656d751de0e68b2d340a95b5681858ed07
SRC="$ROOT/build/corpus/c-testsuite"

if [ ! -d "$SRC/.git" ]; then
    mkdir -p "$ROOT/build/corpus"
    git clone -q "$REPO" "$SRC" || { echo "error: cannot fetch $REPO" >&2; exit 1; }
fi
git -C "$SRC" checkout -q "$PIN" 2>/dev/null ||
    { git -C "$SRC" fetch -q origin && git -C "$SRC" checkout -q "$PIN"; } ||
    { echo "error: cannot check out $PIN" >&2; exit 1; }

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
# timeout without coreutils: perl's alarm
run5() { perl -e 'alarm 5; exec @ARGV' "$@"; }

tests=("$@")
if [ ${#tests[@]} -eq 0 ]; then
    for f in "$SRC"/tests/single-exec/*.c; do tests+=("$(basename "$f" .c)"); done
fi

pass=0; fail=0; regress=(); fixed=()
cd "$TMP"   # some tests write files to the working directory
for n in "${tests[@]}"; do
    src="$SRC/tests/single-exec/$n.c"
    ok=1
    for m in jit aot O; do
        case $m in
            jit) run5 $H -jit "$src" > out 2>err; rc=$? ;;
            aot) $H "$src" -o bin 2>err && run5 ./bin > out 2>>err; rc=$? ;;
            O)   $H -O "$src" -o bin 2>err && run5 ./bin > out 2>>err; rc=$? ;;
        esac
        if [ $rc -ne 0 ] || ! diff -q "$src.expected" out >/dev/null 2>&1; then
            ok=0; break
        fi
    done
    known=0; grep -qx "$n" "$HERE/known-failures.txt" && known=1
    if [ $ok -eq 1 ]; then
        pass=$((pass+1)); [ $known -eq 1 ] && fixed+=("$n")
    else
        fail=$((fail+1)); [ $known -eq 0 ] && regress+=("$n [$m]")
    fi
done

echo "corpus: $pass passed, $fail failed (all of -jit, AOT, -O)"
[ ${#fixed[@]} -gt 0 ] && echo "now passing, drop from known-failures.txt: ${fixed[*]}"
if [ ${#regress[@]} -gt 0 ]; then
    echo "REGRESSIONS: ${regress[*]}"; exit 1
fi

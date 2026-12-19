#!/usr/bin/env bash
# hcc's speed against the C compiler's. Each kernel of kernels.c, and Lua
# running work.lua, built by cc -O2 (-ffp-contract=off: hcc rounds every
# float operation, so the results must match bit for bit), by hcc and by
# hcc -O. Prints the best of N runs and hcc -O's time over cc's.
#
#   ./src/bench/run.sh [-n N] [kernel ...]      (HCC=, CC= override)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
HCC="${HCC:-$ROOT/hcc}"
CC="${CC:-cc}"
N=5
[ "${1:-}" = "-n" ] && { N=$2; shift 2; }
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
PREFIX="$ROOT/build/test-prefix"
mkdir -p "$PREFIX/include/hcc-c" "$PREFIX/lib" "$ROOT/build/test-lib"
cp "$ROOT/src/holyc-lib/tos.HH" "$PREFIX/include/tos.HH"
cp -R "$ROOT"/src/holyc-lib/c/. "$PREFIX/include/hcc-c/"
(cd "$ROOT/build/test-lib" &&
 "$HCC" -fPIC -lib tos --install-dir="$PREFIX" "$ROOT/src/holyc-lib/all.HC") \
    >/dev/null 2>&1 || { echo "error: failed to build libtos" >&2; exit 1; }
H="$HCC --install-dir=$PREFIX"

"$CC" -O2 -ffp-contract=off -w "$HERE/kernels.c" -o "$TMP/k.cc" || exit 1
$H "$HERE/kernels.c" -o "$TMP/k.hcc" || exit 1
$H -O "$HERE/kernels.c" -o "$TMP/k.hccO" || exit 1

LUA="$ROOT/build/ark-home/src/lua"
if [ -f "$LUA/onelua.c" ]; then
    "$CC" -O2 -ffp-contract=off -w -I"$LUA" "$LUA/onelua.c" -o "$TMP/lua.cc" -lm &&
    $H "$LUA/onelua.c" -I"$LUA" -o "$TMP/lua.hcc" 2>/dev/null &&
    $H -O "$LUA/onelua.c" -I"$LUA" -o "$TMP/lua.hccO" 2>/dev/null || LUA=
else
    echo "note: no Lua (ark fetch lua, or make libs-test, puts it in build/ark-home)"
    LUA=
fi

kernels=("$@")
[ ${#kernels[@]} -eq 0 ] && kernels=(fib sieve nbody fnv sort matmul interp lua)

# one run's seconds: a kernel prints them on stderr; Lua is timed here
once() {
    if [ "$1" = lua ]; then
        { /usr/bin/time -p "$2" "$HERE/work.lua" >/dev/null; } 2>&1 |
            awk '/^real/ {print $2}'
    else
        "$2" "$1" 2>&1 >/dev/null
    fi
}
min() { awk -v a="$1" -v b="$2" 'BEGIN {print (a < b) ? a : b}'; }

# best of N for each build, taking the three in turn on every round so a
# change in the machine's load falls on all of them alike
best3() {
    local bc=999999 bh=999999 bo=999999
    for ((r = 0; r < N; r++)); do
        bc=$(min "$(once "$1" "$2")" "$bc")
        bh=$(min "$(once "$1" "$3")" "$bh")
        bo=$(min "$(once "$1" "$4")" "$bo")
    done
    echo "$bc $bh $bo"
}

status=0
printf "%-8s %8s %8s %8s %9s\n" kernel cc hcc "hcc -O" "-O / cc"
for k in "${kernels[@]}"; do
    if [ "$k" = lua ]; then
        [ -z "$LUA" ] && continue
        cc_b="$TMP/lua.cc"; h_b="$TMP/lua.hcc"; o_b="$TMP/lua.hccO"
        want=$("$cc_b" "$HERE/work.lua")
        for b in "$h_b" "$o_b"; do
            [ "$("$b" "$HERE/work.lua")" = "$want" ] ||
                { echo "FAIL lua: $(basename "$b") prints something else"; status=1; }
        done
    else
        cc_b="$TMP/k.cc"; h_b="$TMP/k.hcc"; o_b="$TMP/k.hccO"
        want=$("$cc_b" "$k" 2>/dev/null)
        for b in "$h_b" "$o_b"; do
            [ "$("$b" "$k" 2>/dev/null)" = "$want" ] ||
                { echo "FAIL $k: $(basename "$b") prints something else"; status=1; }
        done
    fi
    read -r tc th to <<< "$(best3 "$k" "$cc_b" "$h_b" "$o_b")"
    printf "%-8s %8.3f %8.3f %8.3f %8.2fx\n" "$k" "$tc" "$th" "$to" \
        "$(awk -v a="$to" -v b="$tc" 'BEGIN {print a / b}')"
done
exit $status

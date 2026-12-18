#!/usr/bin/env bash
# Real C libraries, each with its own test program, built by the system
# C compiler and by hcc (-jit, AOT, -O). Every hcc build must print what
# the C build prints and exit the same way. Fetched once, at pinned
# commits, into build/libs.
#
#   ./src/tests/libs/run.sh [cjson|jsmn|tinyexpr ...]      (HCC=, CC=)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HCC="${HCC:-$ROOT/hcc}"
CC="${CC:-cc}"
LIBS="$ROOT/build/libs"

# name | repo | pinned commit | sources, test program last
MANIFEST="
cjson|https://github.com/DaveGamble/cJSON.git|6d9f2443ab071f86e5d9b43025a40929ec41c46c|cJSON.c test.c
jsmn|https://github.com/zserge/jsmn.git|25647e692c7906b96ffd2b05ca54c097948e879c|test/tests.c
tinyexpr|https://github.com/codeplea/tinyexpr.git|ba2e32bbcc2d1e644a7e132d24c2f542821cabe0|tinyexpr.c smoke.c
"

PREFIX="$ROOT/build/test-prefix"
mkdir -p "$PREFIX/include/hcc-c" "$PREFIX/lib" "$ROOT/build/test-lib" "$LIBS"
cp "$ROOT/src/holyc-lib/tos.HH" "$PREFIX/include/tos.HH"
cp -R "$ROOT"/src/holyc-lib/c/. "$PREFIX/include/hcc-c/"
(cd "$ROOT/build/test-lib" &&
 "$HCC" -fPIC -lib tos --install-dir="$PREFIX" "$ROOT/src/holyc-lib/all.HC") \
    >/dev/null 2>&1 || { echo "error: failed to build libtos" >&2; exit 1; }
H="$HCC --install-dir=$PREFIX"
run20() { perl -e 'alarm 20; exec @ARGV' "$@"; }
# tinyexpr's smoke test prints how long each group took
mask() { sed -E 's/[0-9]+ms$/Nms/'; }

want_libs=("$@")
pass=0; fail=0
while IFS='|' read -r name repo pin files; do
    [ -z "$name" ] && continue
    if [ ${#want_libs[@]} -gt 0 ] && [[ ! " ${want_libs[*]} " =~ " $name " ]]; then
        continue
    fi
    dir="$LIBS/$name"
    if [ ! -d "$dir/.git" ]; then
        git clone -q "$repo" "$dir" || { echo "FAIL $name: cannot fetch"; fail=$((fail+1)); continue; }
    fi
    git -C "$dir" checkout -q "$pin" 2>/dev/null ||
        { git -C "$dir" fetch -q origin && git -C "$dir" checkout -q "$pin"; } ||
        { echo "FAIL $name: cannot check out $pin"; fail=$((fail+1)); continue; }

    work="$(mktemp -d)"
    all="$work/all.c"
    for f in $files; do echo "#include \"$dir/$f\""; done > "$all"
    if ! "$CC" -w "$all" -I"$dir" -lm -o "$work/ref" 2>"$work/ref.err"; then
        echo "FAIL $name: the C compiler rejects it"; head -3 "$work/ref.err"
        fail=$((fail+1)); rm -rf "$work"; continue
    fi
    (cd "$work" && run20 ./ref) 2>/dev/null | mask > "$work/want"
    want_rc=${PIPESTATUS[0]}
    ok=1
    for m in jit aot O; do
        case $m in
            jit) (cd "$work" && run20 $H -jit "$all") 2>"$work/err" | mask > "$work/got"
                 rc=${PIPESTATUS[0]} ;;
            aot) $H "$all" -o "$work/bin" 2>"$work/err" &&
                 (cd "$work" && run20 ./bin) 2>/dev/null | mask > "$work/got"
                 rc=${PIPESTATUS[0]} ;;
            O)   $H -O "$all" -o "$work/bin" 2>"$work/err" &&
                 (cd "$work" && run20 ./bin) 2>/dev/null | mask > "$work/got"
                 rc=${PIPESTATUS[0]} ;;
        esac
        if [ "$rc" -ne "$want_rc" ] || ! diff -q "$work/want" "$work/got" >/dev/null; then
            ok=0; echo "FAIL $name [$m] exit $rc, want $want_rc"
            sed 's/\x1b\[[0-9;]*m//g' "$work/err" | grep -m3 -A3 "error\|ERROR"
            diff "$work/want" "$work/got" | head -6
        fi
    done
    if [ $ok -eq 1 ]; then
        pass=$((pass+1)); echo "ok   $name ($(wc -l < "$work/want" | tr -d ' ') lines of output agree)"
    else
        fail=$((fail+1))
    fi
    rm -rf "$work"
done <<< "$MANIFEST"

echo "libs: $pass passed, $fail failed"
[ $fail -eq 0 ]

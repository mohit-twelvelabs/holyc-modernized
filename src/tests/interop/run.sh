#!/usr/bin/env bash
# C ABI interop: hcc objects must link and agree with the system C
# compiler's objects, in both directions, including structs by value
# (small, >16 bytes, float-only HFAs) and callbacks.
#
#   1. abi probe:  main.c/lib.c split across cc and hcc (plain and -O),
#                  and built whole by hcc (AOT, -jit, -O); every build
#                  must print what the all-cc build prints.
#   2. va_*.c:     structs of every AAPCS class through `...`, caller
#                  and callee split across cc and hcc.
#   3. temple.HC:  HolyC including a C header via -I, linked against
#                  a cc-built object.
#   4. clib_use.HC: the header needs C's rules (variadics, declarators,
#                  macro text), which apply per file.
#   5. zlib_use.HC: the system's own zlib.h, unmodified and found with
#                  -idirafter, from HolyC (AOT, -O, -jit), z_stream too;
#                  expected output from zlib_ref.c built by cc.
#                  Skipped when no zlib.h is installed.
#
#   ./src/tests/interop/run.sh          (HCC=, CC= override)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HCC="${HCC:-$ROOT/hcc}"
CC="${CC:-cc}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

PREFIX="$ROOT/build/test-prefix"
mkdir -p "$PREFIX/include/hcc-c" "$PREFIX/lib" "$ROOT/build/test-lib"
cp "$ROOT/src/holyc-lib/tos.HH" "$PREFIX/include/tos.HH"
cp -R "$ROOT"/src/holyc-lib/c/. "$PREFIX/include/hcc-c/"
if ! (cd "$ROOT/build/test-lib" &&
      "$HCC" -fPIC -lib tos --install-dir="$PREFIX" \
             "$ROOT/src/holyc-lib/all.HC") >"$TMP/libtos.log" 2>&1; then
    echo "error: failed to build libtos" >&2; cat "$TMP/libtos.log" >&2; exit 1
fi
H="$HCC --install-dir=$PREFIX"
LINK="-L$PREFIX/lib -ltos -lm"

pass=0; fail=0
check() { # name want got
    if [ -f "$3" ] && diff -q "$2" "$3" >/dev/null; then
        pass=$((pass+1))
    else
        fail=$((fail+1)); echo "FAIL $1"
        [ -f "$3" ] && diff "$2" "$3" | head -10
    fi
}

cd "$TMP"
# 1. struct-by-value / callback probe
"$CC" -w "$HERE/main.c" "$HERE/lib.c" -o ref && ./ref > want
"$CC" -w -c "$HERE/main.c" -o main_cc.o
"$CC" -w -c "$HERE/lib.c" -o lib_cc.o
for opt in "" "-O"; do
    tag="hcc${opt}"
    $H $opt -c "$HERE/main.c" -o "main_$tag.o" 2>"$tag.err" &&
    $H $opt -c "$HERE/lib.c"  -o "lib_$tag.o" 2>>"$tag.err" || cat "$tag.err"
    "$CC" "main_$tag.o" lib_cc.o $LINK -o "m1$tag" 2>/dev/null && "./m1$tag" > "got1$tag"
    check "abi: $tag main + cc lib" want "got1$tag"
    "$CC" main_cc.o "lib_$tag.o" $LINK -o "m2$tag" 2>/dev/null && "./m2$tag" > "got2$tag"
    check "abi: cc main + $tag lib" want "got2$tag"
done
{ echo '#include <stdio.h>'; cat "$HERE/abi.h";
  grep -hv '#include' "$HERE/lib.c" "$HERE/main.c"; } > whole.c
$H whole.c -o whole 2>/dev/null && ./whole > got_aot;  check "abi: hcc whole AOT" want got_aot
$H -O whole.c -o wholeO 2>/dev/null && ./wholeO > got_O; check "abi: hcc whole -O" want got_O
$H -jit whole.c > got_jit 2>/dev/null;                  check "abi: hcc whole -jit" want got_jit

# 2. structs through `...`: hcc's va_arg against cc's caller and back
"$CC" -w "$HERE/va_main.c" "$HERE/va_lib.c" -o vref && ./vref > vwant
"$CC" -w -c "$HERE/va_main.c" -o va_main_cc.o
"$CC" -w -c "$HERE/va_lib.c" -o va_lib_cc.o
for opt in "" "-O"; do
    tag="hcc${opt}"
    $H $opt -c "$HERE/va_main.c" -o "va_main_$tag.o" 2>/dev/null
    $H $opt -c "$HERE/va_lib.c"  -o "va_lib_$tag.o" 2>/dev/null
    "$CC" "va_main_$tag.o" va_lib_cc.o $LINK -o "v1$tag" 2>/dev/null && "./v1$tag" > "vgot1$tag"
    check "varargs: $tag caller + cc callee" vwant "vgot1$tag"
    "$CC" va_main_cc.o "va_lib_$tag.o" $LINK -o "v2$tag" 2>/dev/null && "./v2$tag" > "vgot2$tag"
    check "varargs: cc caller + $tag callee" vwant "vgot2$tag"
done

# 3. HolyC + C header via -I
"$CC" -w -c "$HERE/temple.c" -I"$HERE" -o temple_cc.o
for opt in "" "-O"; do
    $H $opt -I "$HERE/inc" -c "$HERE/temple.HC" -o "temple_hc$opt.o" 2>"t$opt.err" || cat "t$opt.err"
    "$CC" "temple_hc$opt.o" temple_cc.o $LINK -o "temple$opt" 2>/dev/null &&
        "./temple$opt" > "got_temple$opt"
    check "temple.HC ${opt:-plain} via -I" "$HERE/temple.expected" "got_temple$opt"
done

# 4. HolyC including a header that needs C's rules (per-file C mode)
"$CC" -w -c "$HERE/clib.c" -I"$HERE" -o clib_cc.o
for opt in "" "-O"; do
    $H $opt -I "$HERE/cinc" -c "$HERE/clib_use.HC" -o "clib_use$opt.o" 2>"c$opt.err" || cat "c$opt.err"
    "$CC" "clib_use$opt.o" clib_cc.o $LINK -o "clib_use$opt" 2>/dev/null &&
        "./clib_use$opt" > "got_clib$opt"
    check "clib_use.HC ${opt:-plain}: C header rules" "$HERE/clib_use.expected" "got_clib$opt"
done

# 4b. A quoted include not beside its includer falls back to -I
echo "front=42" > qwant
$H -jit -I "$HERE/qinc" -I "$HERE/qdeep" "$HERE/qinc_use.HC" > qgot 2>&1
check "quoted include through -I" qwant qgot

# 5. A real third-party header, found where the system keeps it.
#    -idirafter puts that dir behind hcc-c, so the system's libc headers
#    (stdio.h, ...) stay shadowed by hcc's and only zlib.h comes from it.
ZH=""
for d in /usr/include "$(xcrun --show-sdk-path 2>/dev/null)/usr/include"; do
    [ -f "$d/zlib.h" ] && [ -f "$d/zconf.h" ] && { ZH="$d"; break; }
done
if [ -n "$ZH" ] && "$CC" -w "$HERE/zlib_ref.c" -lz -o zref 2>/dev/null; then
    ./zref > zwant
    $H -idirafter "$ZH" -clibs=-lz "$HERE/zlib_use.HC" -o zhc 2>zhc.err && ./zhc > zgot
    check "zlib_use.HC AOT: system zlib.h + z_stream" zwant zgot
    $H -O -idirafter "$ZH" -clibs=-lz "$HERE/zlib_use.HC" -o zhcO 2>/dev/null && ./zhcO > zgotO
    check "zlib_use.HC -O" zwant zgotO
    $H -jit -idirafter "$ZH" -clibs=-lz "$HERE/zlib_use.HC" > zgotJ 2>/dev/null
    check "zlib_use.HC -jit (-clibs loads into the JIT)" zwant zgotJ
    [ -s zhc.err ] && cat zhc.err
else
    echo "skip zlib_use.HC: no zlib.h"
fi

if [ $fail -eq 0 ]; then
    printf "interop: \033[0;32m%d passed\033[0m, 0 failed\n" $pass
else
    printf "interop: %d passed, \033[0;31m%d failed\033[0m\n" $pass $fail; exit 1
fi

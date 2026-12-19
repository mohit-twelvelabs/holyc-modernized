#!/usr/bin/env bash
# Real C libraries, each with its own test program, built by the system
# C compiler and by hcc (-jit, AOT, -O). Every hcc build must print what
# the C build prints and exit the same way.
#
# The recipes are Ark Covenants (covenants/<name>/Covenant.HC: source,
# pinned commit, files); `ark judge` fetches each once into
# build/ark-home and runs the comparison. Fails on a failure outside
# known-failures.txt; reports, without failing, a known failure that now
# passes.
#
#   ./src/tests/libs/run.sh [cjson|jsmn|tinyexpr ...]      (HCC=, CC=)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
. "$ROOT/src/tests/ark-env.sh"

if [ $# -gt 0 ]; then pkgs=("$@"); else pkgs=($(ark_covenants)); fi
pass=0; regress=(); known_fail=(); fixed=()
for n in "${pkgs[@]}"; do
    known=0; grep -qx "$n" "$HERE/known-failures.txt" 2>/dev/null && known=1
    if [ $known -eq 1 ]; then
        out="$("$ARK" judge "$n" 2>&1)"; rc=$?
    else
        "$ARK" judge "$n"; rc=$?
    fi
    if [ $rc -eq 0 ]; then
        pass=$((pass+1)); [ $known -eq 1 ] && fixed+=("$n")
        [ $known -eq 1 ] && printf '%s\n' "$out"
    elif [ $known -eq 1 ]; then
        known_fail+=("$n"); echo "known failure: $n"
    else
        regress+=("$n")
    fi
done
echo "libs: $pass passed, ${#known_fail[@]} known failures, ${#regress[@]} new failures ${regress[*]:-}"
[ ${#fixed[@]} -gt 0 ] && echo "libs: now passing, drop from known-failures.txt: ${fixed[*]}"
[ ${#regress[@]} -eq 0 ]

#!/usr/bin/env bash
# Real C libraries, each with its own test program, built by the system
# C compiler and by hcc (-jit, AOT, -O). Every hcc build must print what
# the C build prints and exit the same way.
#
# The recipes are Ark Covenants (covenants/<name>/Covenant.HC: source,
# pinned commit, files); `ark judge` fetches each once into
# build/ark-home and runs the comparison.
#
#   ./src/tests/libs/run.sh [cjson|jsmn|tinyexpr ...]      (HCC=, CC=)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
. "$ROOT/src/tests/ark-env.sh"

if [ $# -gt 0 ]; then pkgs=("$@"); else pkgs=($(ark_covenants)); fi
"$ARK" judge "${pkgs[@]}"

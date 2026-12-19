# Sourced by the test scripts that use Ark. Needs ROOT. Builds libtos
# into build/test-prefix and ark into build/test-bin, from the tree, so
# nothing has to be installed; exports what ark reads.
#
#   HCC=  the hcc to test (default ./hcc)    CC=  the reference compiler
HCC="${HCC:-$ROOT/hcc}"
CC="${CC:-cc}"
PREFIX="$ROOT/build/test-prefix"
mkdir -p "$PREFIX/include/hcc-c" "$PREFIX/lib" "$ROOT/build/test-lib" \
         "$ROOT/build/test-bin"
cp "$ROOT/src/holyc-lib/tos.HH" "$PREFIX/include/tos.HH"
cp -R "$ROOT"/src/holyc-lib/c/. "$PREFIX/include/hcc-c/"
(cd "$ROOT/build/test-lib" &&
 "$HCC" -fPIC -lib tos --install-dir="$PREFIX" "$ROOT/src/holyc-lib/all.HC") \
    >/dev/null 2>&1 || { echo "error: failed to build libtos" >&2; exit 1; }
ARK="$ROOT/build/test-bin/ark"
(cd "$ROOT/build/test-bin" &&
 "$HCC" --install-dir="$PREFIX" "$ROOT/src/ark/Shell.HC" -o "$ARK") ||
    { echo "error: failed to build ark" >&2; exit 1; }
export ARK_HCC="$HCC --install-dir=$PREFIX"
export ARK_CC="$CC"
export ARK_HOME="$ROOT/build/ark-home"
export ARK_REGISTRY="$ROOT/covenants"
# Every Covenant in the registry, by name
ark_covenants() {
    for c in "$ARK_REGISTRY"/*/Covenant.HC; do basename "$(dirname "$c")"; done
}

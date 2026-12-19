#!/usr/bin/env bash
# Ark, the package tool, on local fixtures (no network): new, build,
# run, uses, judge and baptize work, and judge fails when hcc and cc
# disagree on output, exit status or termination.
#
#   ./src/tests/ark/run.sh        (HCC=, CC= override)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
. "$ROOT/src/tests/ark-env.sh"
FIX="$HERE/fixtures"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
# Fixtures write their builds beside themselves; keep the tree clean
cp -R "$FIX" "$TMP/fixtures"
FIX="$TMP/fixtures"

pass=0; fail=0
check() { # name, want exit, want output (grep -E per line), command...
    local name="$1" wrc="$2" want="$3"; shift 3
    local out rc
    out="$("$@" 2>&1)"; rc=$?
    local ok=1
    [ "$rc" -eq "$wrc" ] || ok=0
    while IFS= read -r pat; do
        [ -z "$pat" ] && continue
        grep -qE -- "$pat" <<< "$out" || { ok=0; echo "  missing: $pat"; }
    done <<< "$want"
    if [ $ok -eq 1 ]; then
        pass=$((pass+1))
    else
        fail=$((fail+1)); echo "FAIL $name: exit $rc, want $wrc"
        head -20 <<< "$out" | sed 's/^/  | /'
    fi
}

cd "$TMP"
check "new" 0 "created genesis/Covenant.HC" "$ARK" new genesis
check "new twice" 2 "genesis already exists" "$ARK" new genesis
check "run" 0 "the Word was genesis" "$ARK" run genesis
check "build" 0 "built .*/genesis/build/genesis" "$ARK" build genesis
check "built binary" 0 "the Word was genesis" ./genesis/build/genesis
check "info" 0 "^name     psalter
^test     test/psalter_test.c
^defines  PSALTER_PRAISE PSALTER_LOUD$" "$ARK" info "$FIX/psalter"

# HolyC calling a C library it uses; argument passing and exit status
check "uses, run" 7 "^23: The LORD is my shepherd$
^arg x$
^arg y z$" "$ARK" run "$FIX/hymn" -- x "y z"
check "uses, build -O" 0 "built" "$ARK" build -O "$FIX/hymn" -o "$TMP/hymn"
check "uses, binary" 6 "^23: The LORD is my shepherd$" "$TMP/hymn" w

# A program ended by a signal: the shell's 128+n, as for a crash
check "run, killed" 143 "" "$ARK" run "$FIX/smite"

check "judge agrees" 0 "^ok   psalter \(5 lines of output agree\)
judge: 1 passed, 0 failed" "$ARK" judge "$FIX/psalter"
check "baptize --judge" 0 "^ok   psalter baptized" \
    "$ARK" baptize --judge "$FIX/psalter"
check "baptized files" 0 "" test -s "$FIX/psalter/build/holy/00-psalter.HC" \
    -a -s "$FIX/psalter/build/holy/01-psalter_test.HC"

# a `static` name in one C file must not clash with the same in another
check "statics, judge" 0 "^ok   brothers \(2 lines of output agree\)" \
    "$ARK" judge "$FIX/brothers"
check "statics, baptize --judge" 0 "^ok   brothers baptized" \
    "$ARK" baptize --judge "$FIX/brothers"

# installed as <prefix>/bin/ark and run by bare name from $PATH, ark
# finds its hcc beside it and its registry in <prefix>/share/ark
mkdir -p "$TMP/pfx/bin" "$TMP/pfx/share/ark/covenants" "$TMP/pfx/include/ark"
cp "$ARK" "$TMP/pfx/bin/ark"
cp "$ROOT/src/ark/Covenant.HH" "$TMP/pfx/include/ark/"
printf '#!/bin/sh\nexec %s "$@"\n' "$ARK_HCC" > "$TMP/pfx/bin/hcc"
chmod +x "$TMP/pfx/bin/hcc"
cp -R "$FIX/brothers" "$TMP/pfx/share/ark/covenants/brothers"
check "bare name, registry" 0 "^name     brothers" \
    env -u ARK_REGISTRY -u ARK_HCC PATH="$TMP/pfx/bin:$PATH" ark info brothers
check "bare name, judge" 0 "^ok   brothers" \
    env -u ARK_REGISTRY -u ARK_HCC PATH="$TMP/pfx/bin:$PATH" ark judge brothers

# The package manager: list, search, add, install, uninstall
check "list" 0 "^cjson +[0-9.]+ +JSON parser
^zlib " "$ARK" list
check "search" 0 "^cjson
^jsmn " "$ARK" search JSON
check "search, none" 0 "no package matches 'zzz'" "$ARK" search zzz
mkdir -p "$TMP/chapel"
cp -R "$TMP/genesis/." "$TMP/chapel/"
printf '#include "psalter.h"\n"%%d psalms\\n", psalter_count();\n' > "$TMP/chapel/Main.HC"
check "add" 0 "genesis now uses psalter 1.0.0" \
    sh -c "cd '$TMP/chapel' && '$ARK' add '$FIX/psalter'"
check "add twice" 2 "already uses" sh -c "cd '$TMP/chapel' && '$ARK' add '$FIX/psalter'"
check "added, runs" 0 "^4 psalms$" "$ARK" run "$TMP/chapel"
check "install" 0 "installed $ARK_HOME/bin/genesis" "$ARK" install "$TMP/chapel"
check "installed binary" 0 "^4 psalms$" "$ARK_HOME/bin/genesis"
check "uninstall" 0 "uninstalled genesis" "$ARK" uninstall genesis
check "uninstall twice" 2 "genesis is not installed" "$ARK" uninstall genesis

# The converter: psalter's C as a HolyC package, which must stand alone:
# with the C gone it is judged against what cc printed, and a HolyC
# program uses it
cp -R "$FIX/psalter" "$TMP/psalter-c"
check "baptize --into" 0 "^ok   psalter baptized
^wrote $TMP/holy-psalter
^ok   psalter.holy \\(5 lines of output, as expected\\)" \
    "$ARK" baptize "$TMP/psalter-c" --into="$TMP/holy-psalter"
rm -rf "$TMP/psalter-c" "$TMP/holy-psalter/build"
check "holy package, alone" 0 "^ok   psalter.holy" "$ARK" judge "$TMP/holy-psalter"
check "holy package, no C" 1 "" sh -c "find '$TMP/holy-psalter' -name '*.c' | grep ."
mkdir -p "$TMP/vespers"
printf 'Name("vespers");\nHolyC("Main.HC");\nUses("../holy-psalter");\n' > "$TMP/vespers/Covenant.HC"
printf '#include "psalter.h"\n"%%s\\n", psalter_find(100)->first_line;\n' > "$TMP/vespers/Main.HC"
check "holy package, used" 0 "^Make a joyful noise$" "$ARK" run "$TMP/vespers"
mkdir -p "$TMP/not-ark"
check "into: not ark's" 2 "not-ark exists, and ark did not write it" \
    "$ARK" baptize "$FIX/psalter" --into="$TMP/not-ark"

# From HolyC, in the REPL: an error is thrown back to the caller, which
# goes on; the next call works
printf '#include "%s"\n"first %%d\\n", ArkInfo("nowhere");\n"second %%d\\n", ArkInfo("%s");\n' \
    "$ROOT/src/ark/Ark.HC" "$FIX/psalter" > "$TMP/repl.in"
check "REPL: caught, then works" 0 "no Covenant.HC for 'nowhere'
^first 2$
^name     psalter
^second 0$" sh -c "HOME='$TMP' $ARK_HCC -repl < '$TMP/repl.in'"

# judge must fail when hcc and cc disagree, in every mode
check "judge: output" 1 "FAIL diverge-output \[aot\]
FAIL diverge-output \[O\]
FAIL diverge-output \[jit\]
^> hcc" "$ARK" judge "$FIX/diverge-output"
check "judge: exit" 1 "FAIL diverge-exit \[aot\] exit 4, want 3
FAIL diverge-exit \[jit\] exit 4, want 3" "$ARK" judge "$FIX/diverge-exit"
check "judge: timeout" 1 "FAIL diverge-hang \[aot\] exit 142, want 0
FAIL diverge-hang \[jit\] exit 142, want 0" "$ARK" judge "$FIX/diverge-hang"
check "judge: one of several" 1 "^ok   psalter
judge: 1 passed, 1 failed" "$ARK" judge "$FIX/psalter" "$FIX/diverge-exit"

# Covenants that are wrong are refused, with where and why
check "unknown key" 2 "bad-key/Covenant.HC:2:1
Tset\\(\"d.c\"\\);
the Covenant did not run" "$ARK" info "$FIX/bad-key"
check "source without pin" 2 "a Source needs a pin" "$ARK" info "$FIX/no-pin"
check "uses cycle" 2 "uses cycle-., which uses it back" "$ARK" build "$FIX/cycle-a"
check "no such package" 2 "no Covenant.HC for 'nowhere'" "$ARK" info nowhere
check "registry name" 0 "^name     cjson" "$ARK" info cjson

echo "ark: $pass passed, $fail failed"
[ $fail -eq 0 ]

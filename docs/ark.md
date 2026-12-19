# Ark: the package manager
`ark`, installed beside `hcc`, is hcc's package manager, written in
HolyC (`src/ark/Ark.HC`). As TempleOS's build scripts were HolyC
programs, so is a package's recipe: `Covenant.HC`, run by Ark with
`Covenant.HH`, which defines what it may call:

```
Name("cjson");
Version("1.7.18");
Source("https://github.com/DaveGamble/cJSON.git",
       "6d9f2443ab071f86e5d9b43025a40929ec41c46c");
C("cJSON.c");
Test("test.c");
```

`C`, `HolyC` and `Units` list the sources (`Units` are HolyC files built
one by one, as C files are), and `Test` the program `ark run` and
`ark judge` build. `Include` lists `-I` directories (the default is the
source root), `Defines` `-D` names, `CLibs` linker arguments, and `Uses`
the packages it builds on: registry names or paths relative to the
Covenant. Lists add up over several calls. A `Source` needs a pin (a
commit), so every build is the same. `Mask` is a `sed -E` pattern
blanked in judged output (timings), `Timeout` is in seconds,
`RunIn("dir")` runs the test from a directory under the source root
(for a test that opens data files beside it), and `Mine("f")` is a file
beside the Covenant: a test of our own, for a library whose tests need
more than a C compiler. Being HolyC, a Covenant can
decide things: `if (...) Defines("X");`. A misspelt call is an hcc
error at its line in `Covenant.HC`.

Ark never runs a package's own build scripts. hcc compiles each C file
to its own object, with its package's defines, and links them into the
program it compiles last: the test, or a root that `#include`s every
HolyC file, as TempleOS builds a program. Under `-jit` the objects are
loaded as one shared library. zlib's 15 files build this way.

```
ark list                      # every package: name, version, about
ark search json               # those that mention json
ark new psalm                 # psalm/Covenant.HC and psalm/Main.HC
cd psalm && ark add cjson     # Uses("cjson"); goes into its Covenant
ark install psalm             # built -O into $ARK_HOME/bin
ark run psalm -- a b          # under hcc -jit
ark build psalm -O            # psalm/build/psalm
ark judge cjson               # cc vs hcc -jit, AOT and -O must agree
ark baptize --judge cjson     # each C file as HolyC, judged the same
```

`ark baptize <pkg> --into` converts a C package into a HolyC one:
every C file baptized, judged against cc, and, only if all agree,
written to `$ARK_HOME/holy/<name>` (or `--into=dir`) as `<name>.holy`:
the HolyC as `Units`, the headers the C includes, the upstream licence,
and `expect.txt`, what cc's build printed. The package is then judged
alone against `expect.txt`, with no C file present, and a HolyC program
uses it with `Uses("cjson.holy");`. 21 of the 23 packages in
`covenants/` convert this way: cJSON, crypto-algorithms, fe, inih, jsmn,
Lua 5.4 (25,000 lines of HolyC), lz4, map, md4c, Monocypher, parson,
picohttpparser, sds, stb_ds, tiny-AES, tinyexpr, utf8proc, uthash, vec,
xxHash and zlib. btree needs C11 atomics and http-parser's test a
variable-length array, neither of which hcc has. Two limits: the public headers stay C headers (hcc
reads them in C mode), so a header-only library such as jsmn keeps its
code in C; and a package that `Uses` another is not converted yet.

Ark is also a HolyC library, for the REPL, as TempleOS's tools were
functions called from its shell. An error is thrown back to the caller
(`try`/`catch`) instead of ending the session:

```
$ hcc -repl
> #include <ark/Ark.HC>
> ArkRun("psalm");
> ArkJudge("cjson");
> Ark("build psalm -O");
```

A HolyC program uses a C library by naming it: with `Uses("cjson");` in
its Covenant, `#include "cJSON.h"` and calls to `cJSON_Parse` work from
`Main.HC`, whose top-level code is the program, as in TempleOS. Fetched
sources and builds go in `$ARK_HOME` (default `~/.ark`). Named packages
come from `<prefix>/share/ark/covenants` (`$ARK_REGISTRY`), which
`./covenants` installs to. `$ARK_HCC` (default: the `hcc` beside `ark`)
and `$ARK_CC` choose the compilers (`$ARK_CC` also links the shared
library for `-jit`). `make libs-test` judges every Covenant there, and
`make ark-test` tests Ark itself.

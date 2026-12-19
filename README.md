<p align="center">
  <img src="assets/banner.svg" alt="HolyC Modernized: Terry A. Davis's language, compiled for today" width="100%"/>
</p>

<p align="center">
  <a href="COPYING"><img alt="License: BSD-2-Clause" src="https://img.shields.io/badge/license-BSD--2--Clause-0000aa?style=flat-square"/></a>
  <img alt="Targets: AArch64 and x86_64" src="https://img.shields.io/badge/targets-AArch64%20%C2%B7%20x86__64-aa0000?style=flat-square"/>
  <img alt="Platforms: macOS and Linux" src="https://img.shields.io/badge/platforms-macOS%20%C2%B7%20Linux-00aa00?style=flat-square"/>
  <img alt="Modes: AOT, JIT and REPL" src="https://img.shields.io/badge/modes-AOT%20%C2%B7%20JIT%20%C2%B7%20REPL-aa00aa?style=flat-square"/>
  <img alt="Written in C, with tools in HolyC" src="https://img.shields.io/badge/written%20in-C%20%2B%20HolyC-555555?style=flat-square"/>
</p>

<p align="center">
  <b>A HolyC compiler, JIT and REPL that also compiles real C.</b><br/>
  Call any C library from HolyC, convert C to HolyC, and manage packages with a package manager written in HolyC.
</p>

<p align="center">
  <a href="#-get-started">Get started</a> ·
  <a href="#-in-the-beginning">Background</a> ·
  <a href="#-whats-new-here">What's new</a> ·
  <a href="#%EF%B8%8F-how-it-works">How it works</a> ·
  <a href="#%EF%B8%8F-baptize-c-becomes-holyc">Baptize</a> ·
  <a href="#-ark-the-package-manager">Ark</a> ·
  <a href="#%EF%B8%8F-performance">Performance</a> ·
  <a href="docs/">Docs</a>
</p>

---

```hc
U0 Greet(U8 *who = "world")       // default arguments
{
  "Hello, %s!\n", who;             // a lone string is a print statement
}

Greet;                             // no parens needed, and no main():
Greet("Terry");                    // top-level code just runs
```

## ⚡ Get started

You need a C compiler (clang or gcc), `make` and `cmake`. macOS on Apple
Silicon is the best-tested platform. Linux on x86_64 and AArch64 also builds.
On Windows, use [WSL2](https://learn.microsoft.com/windows/wsl/install).

**1. Build and install** (pick a prefix; `$HOME/.local` needs no sudo):

```sh
git clone https://github.com/mohit-twelvelabs/holyc-modernized.git
cd holyc-modernized
make C_COMPILER=cc INSTALL_PREFIX="$HOME/.local"
make install
export PATH="$HOME/.local/bin:$PATH"      # add this to your shell profile
```

> [!IMPORTANT]
> The install prefix is built into `hcc`, so give the same `INSTALL_PREFIX`
> every time you run `make`. Running `make` without it means `/usr/local`
> (then `sudo make install`).

**2. Run something:**

```sh
hcc -jit examples/hello.HC          # JIT: compile in memory and run
hcc examples/tour.HC -o tour        # AOT: a native executable
./tour
hcc -O examples/tour.HC -o tour     # optimised
hcc -repl                           # talk to it
```

<p align="center">
  <img src="assets/repl.svg" alt="A REPL session: define Sq, call it, print a string" width="720"/>
</p>

**3. Use C from HolyC.** A HolyC file can `#include` a real C header and
call into it ([examples/c-interop.HC](examples/c-interop.HC)):

```hc
#include <string.h>
#include <stdlib.h>

I32 Cmp(U0 *a, U0 *b) { return *a(I64 *) - *b(I64 *); }

I64 nums[6] = {42, 7, 19, 3, 88, 1};
qsort(nums, 6, sizeof(I64), &Cmp);
"strlen says %d\n", strlen("Let there be light");
```

**4. Convert C to HolyC, and make a package:**

```sh
hcc -baptize examples/baptize/collatz.c -o collatz.HC
hcc -jit collatz.HC                 # prints exactly what the C prints

ark new psalm                       # psalm/Covenant.HC + psalm/Main.HC
cd psalm
ark add cjson                       # depend on a C library
```

Now `Main.HC` can use cJSON as if it were HolyC:

```hc
#include "cJSON.h"

cJSON *psalm = cJSON_Parse("{\"psalm\": 23, \"verse\": \"The Lord is my shepherd\"}");
"Psalm %d: %s\n", cJSON_GetObjectItem(psalm, "psalm")->valueint,
                  cJSON_GetObjectItem(psalm, "verse")->valuestring;
cJSON_Delete(psalm);
```

```sh
ark run .                           # fetches cJSON, builds it with hcc, runs under the JIT
# Psalm 23: The Lord is my shepherd
ark install .                       # a native, optimised binary in ~/.ark/bin
```

All of these are in [`examples/`](examples/).

## 📜 In the beginning

<table>
<tr>
<td width="62%">

**Terry A. Davis** (1969–2018) spent about a decade writing an entire
operating system alone: **TempleOS**. He wrote its kernel, compiler,
graphics, editor, games and documentation himself, in a language he also
designed: **HolyC**, short for "Holy C".

HolyC is C, reshaped by someone who used it all day:

- **The shell is the compiler.** There is no separate scripting language.
  Each command you type at the TempleOS prompt is HolyC, compiled just in
  time and run at once.
- **Less ceremony.** A string on its own is a `printf`. A function with
  no arguments needs no `()`. Code at the top level of a file runs; there
  is no `main`.
- **Honest types.** `U0` (void), `U8`, `I64`, `F64` and friends say their
  size in their name.
- **Classes with inheritance**, default arguments, `switch` ranges, and
  `try` / `catch` / `throw`.

TempleOS ran in a 640×480, 16-colour VGA mode with no networking and no
memory protection. That simplicity was intentional. Terry called it a
"modern x86_64 Commodore 64".

</td>
<td width="38%">

```
 TempleOS
   └─ HolyC: JIT, shell, everything
        │
 holyc-lang
   └─ hcc: HolyC for macOS & Linux
        │   AOT · JIT · REPL · LSP
        │
 holyc-modernized   ← this repo
   └─ + real C, Baptize, Ark,
        register allocation, speed
```

</td>
</tr>
</table>

This repository builds on **[holyc-lang](https://github.com/Jamesbarford/holyc-lang)**,
James Barford-Evans's HolyC compiler (`hcc`) for modern systems, which
already had AOT and JIT compilation, a REPL, an LSP, and a HolyC standard
library (strings, hash tables, JSON, networking, threads and more). This
fork takes it further, in the spirit of TempleOS: one compiler that does
everything, the tools written in HolyC, and no build systems you didn't
write.

## ✨ What's new here

| | |
|---|---|
| 🧱 **Real C** | A full C front end inside the same compiler: a real preprocessor, typedefs, designated initialisers, compound literals, bitfields, function pointer tables, C variadics on the platform ABI, `static` linkage, and C's arithmetic conversions. 212 of 220 [c-testsuite](https://github.com/c-testsuite/c-testsuite) programs pass. |
| 🤝 **HolyC ⇄ C** | The language is chosen per file. A HolyC program can `#include` a real C header and call any C library. hcc objects and cc objects link in both directions. |
| ✝️ **Baptize** | `hcc -baptize file.c` turns C into HolyC that compiles and prints exactly what the C did. **21 real C libraries** convert this way, Lua 5.4 among them (about 25,000 lines of HolyC). |
| 📦 **Ark** | A package manager **written in HolyC**. Each package recipe is a HolyC program (`Covenant.HC`), pinned to a commit. Ark builds packages with hcc and never runs their build scripts. Its registry has 23 C libraries. |
| 🚀 **Speed** | Register promotion and register sharing, an interference-graph allocator, switch trees, and an AArch64 peephole pass. hcc `-O` runs within 0.95× to 2× of `cc -O2` (see [Performance](#%EF%B8%8F-performance)). |
| 🧪 **Proof** | Differential tests against clang, a pinned C corpus, 23 libraries judged against cc, and 288 programs that must survive conversion to HolyC. `make check` runs them all. |

## ⚙️ How it works

hcc is one self-contained program, about 79,000 lines of C. It reads HolyC
or C, lowers it to an SSA IR, allocates registers, selects machine code,
and **encodes the bytes itself**. Your C compiler is used only to link.

```mermaid
flowchart TD
    SRC["📄 HolyC / C source"] --> FE["Lexer + preprocessor<br/>Parser → AST<br/><i>C rules per file</i>"]
    FE --> IR["SSA IR"]
    IR --> OPT["Optimiser<br/>fold · DCE · inline<br/>switch trees"]
    OPT --> RA["Register allocator<br/>liveness · promotion<br/>sharing"]
    RA --> BE["AArch64 / x86_64<br/>instruction selection<br/>+ peephole"]
    BE --> ENC["Built-in encoder"]
    ENC --> OBJ["🗂️ Mach-O / ELF object"]
    ENC --> JIT["⚡ JIT memory<br/>-jit · -repl"]
    ENC --> ASM["📝 assembly (-S)"]
    FE -.->|"-baptize"| HC["✝️ HolyC source"]
```

The full tour, file by file, is in **[docs/architecture.md](docs/architecture.md)**.

## ✝️ Baptize: C becomes HolyC

Baptize prints back the program hcc *parsed*, not the text it read. The
HolyC it writes is exactly what the compiler understood: C's implicit
conversions become explicit, and `struct`s become `class`es.

**In:** `collatz.c`

```c
struct stats { unsigned long steps;
               unsigned long peak; };

static struct stats collatz(unsigned long n) {
    struct stats s = {0, n};
    while (n != 1) {
        n = (n % 2) ? 3 * n + 1 : n / 2;
        if (n > s.peak) s.peak = n;
        s.steps++;
    }
    return s;
}
```

**Out:** `hcc -baptize collatz.c -o collatz.HC`

```hc
class stats
{
  U64 steps;
  U64 peak;
};

static stats collatz(U64 n)
{
  stats s = {.steps = 0, .peak = n};
  while (n != 1)
  {
    n = (n % 2) ? ((3 * n) + 1) : (n / 2);
    if (n > s.peak)
    {
      s.peak = n;
    }
    s.steps++;
  }
  return s;
}
```

Every conversion is **judged**: the HolyC must print exactly what `cc`'s
build prints. `ark baptize <pkg> --into` converts a whole C library into a
HolyC package, and writes it only if every file passes. Converted so far:
cJSON, crypto-algorithms, fe, inih, jsmn, **Lua 5.4**, lz4, map, md4c,
Monocypher, parson, picohttpparser, sds, stb_ds, tiny-AES, tinyexpr,
utf8proc, uthash, vec, xxHash and **zlib**. More in
**[docs/baptize.md](docs/baptize.md)**.

## 📦 Ark: the package manager

The Ark of the Covenant carried the tablets. This Ark carries
**Covenants**: one HolyC program per package, which TempleOS would have
recognised as a build script.

```hc
// covenants/cjson/Covenant.HC
Name("cjson");
Version("1.7.18");
About("JSON parser in ANSI C");
Source("https://github.com/DaveGamble/cJSON.git",
       "6d9f2443ab071f86e5d9b43025a40929ec41c46c");   // pinned commit
C("cJSON.c");
Test("test.c");
```

```mermaid
flowchart LR
    COV["Covenant.HC"] -->|"fetch at the pinned commit"| SRC["source"]
    SRC -->|"hcc -c, file by file"| OBJ["objects"]
    OBJ -->|"ark build / install"| BIN["native binary"]
    OBJ -->|"ark run"| JIT["JIT run"]
    SRC -->|"ark judge"| CMP{"cc vs hcc<br/>-jit · AOT · -O"}
    SRC -->|"ark baptize --into"| HOLY["HolyC package"]
```

```sh
ark list                     # every package: name, version, about
ark search json              # find one
ark new psalm && cd psalm    # a new package of your own
ark add cjson                # depend on one
ark run . -- a b             # run under hcc -jit, with arguments
ark build . -O               # a native binary in ./build
ark install .                # build -O into $ARK_HOME/bin (~/.ark/bin)
ark judge zlib               # cc and hcc must agree, byte for byte
```

Because a Covenant is HolyC, it can make decisions: `if (...) Defines("X");`.
Ark is also a library you can drive from the REPL, as TempleOS tools
were: `ArkRun("psalm");`. More in **[docs/ark.md](docs/ark.md)**.

## 🏎️ Performance

<p align="center">
  <img src="assets/benchmarks.svg" alt="hcc -O time relative to cc -O2: sieve 0.95x, fnv 1.12x, interp 1.13x, nbody 1.56x, matmul 1.59x, lua 1.83x, sort 1.91x, fib 1.99x" width="760"/>
</p>

These are measured with `src/bench/run.sh`, which builds each kernel with
`cc -O2`, `hcc` and `hcc -O` and alternates the three builds on every
round, so changes in machine load fall on all of them alike. Expect ±10%
from run to run. Recent wins:

- **Register sharing**: locals whose lives never overlap share one
  register. In Lua's interpreter loop, stack stores fell from 606 to 205
  and stack loads from 1035 to 176.
- **Deep frame slots** are reached from `sp` in one instruction instead
  of two. That made Lua about 9% faster.
- **Switch trees** replace linear chains of compares, and **load
  folding** turns `ldr` + `sxtw` into one `ldrsw`.

What is left is mostly inlining (clang inlines about 12% of Lua's time
away) and loop-invariant hoisting. See **[docs/performance.md](docs/performance.md)**.

## 🗺️ Repository map

```
holyc-modernized/
├── src/                 the compiler, in C
│   ├── lexer.c parser.c        front end: HolyC + C, preprocessor
│   ├── ir*.c                   SSA IR, optimiser, inliner, register allocator
│   ├── aarch64.c x86_64.c      instruction selection
│   ├── machine/                MIR, peephole, encoders, Mach-O/ELF, JIT
│   ├── baptize.c               C → HolyC
│   ├── repl.c lsp.c            the REPL and the language server
│   ├── ark/                    Ark, the package manager (HolyC)
│   ├── holyc-lib/              the HolyC standard library + C headers
│   ├── bench/                  benchmarks vs cc
│   └── tests/                  every test suite
├── covenants/           23 package recipes (Covenant.HC)
├── examples/            small programs to start from
├── docs/                guide, architecture, Baptize, Ark, performance
└── assets/              the pictures in this README
```

## 🧪 Testing

```sh
make check          # all of it: unit ×3 (AOT, JIT, -O), cdiff vs clang, interop,
                    # c-testsuite corpus, 23 libraries, Baptize, Ark
make lsp-test       # the language server
make machine-test   # encoders, disassemblers, MIR
```

## 🚧 Status

This is a hobby compiler, made with love. It is well tested, but it is not
a production toolchain.

- **Best on macOS / Apple Silicon.** The optimiser work in this fork has
  been measured on AArch64 only. x86_64 is supported, but it does not
  promote locals to registers, and this fork's changes are not yet
  tested there.
- **Linux:** C variadics written in HolyC (`extern "c" ...`) are implemented
  for arm64 macOS only, so CI's Linux legs fail that one unit test
  (`88_c_varargs.HC`). Everything else in the unit suites passes there.
- **Known C gaps:** C11 atomics, variable-length arrays, `_Generic`, wide
  characters, Duff's device. 8 of 220 c-testsuite programs fail.
- **Baptize** refuses packed structs, and keeps C headers as C.

## 🙏 Credits

- **Terry A. Davis**, for TempleOS and HolyC. [templeos.org](https://templeos.org)
- **James Barford-Evans** and the
  [holyc-lang](https://github.com/Jamesbarford/holyc-lang) contributors,
  for `hcc`, on which all of this stands. Its docs live at
  [holyc-lang.com](https://holyc-lang.com/).
- The authors of every library in `covenants/`, for code worth converting.

Licensed under the BSD 2-Clause licence, as upstream. See [COPYING](COPYING).

<p align="center"><sub><code>U0 Main() { "Thank you, Terry.\n"; }</code></sub></p>

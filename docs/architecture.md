# How hcc works

hcc is one C program, about 79,000 lines of C, and it needs no other tools.
It reads HolyC or C, lowers it to an SSA-based IR, picks machine instructions
for x86_64 or AArch64, and encodes them itself. The output is an object file,
assembly text (`-S`), or executable memory for the JIT and the REPL. The
system C compiler is used only to link.

```mermaid
flowchart TD
    SRC["HolyC .HC / .HH<br/>C .c / .h"] --> LEX["lexer.c<br/>tokens + preprocessor"]
    LEX --> PARSE["parser.c · prslib.c<br/>AST, types, C rules per file"]
    PARSE --> IR["ir.c<br/>SSA IR"]
    IR --> OPT["ir-optimise.c · ir-inliner.c<br/>fold · DCE · forwarding · inline"]
    OPT --> RA["ir-regalloc.c<br/>liveness · promotion · sharing"]
    RA --> SEL{"backend"}
    SEL --> A64["aarch64.c"]
    SEL --> X64["x86_64.c"]
    A64 --> MIR["machine/<br/>MIR · peephole · encoder"]
    X64 --> MIR
    MIR --> OBJ["Mach-O / ELF object<br/>→ cc links"]
    MIR --> JIT["JIT memory<br/>hcc -jit · hcc -repl"]
    MIR --> ASM["assembly text<br/>hcc -S"]
    PARSE -.->|"hcc -baptize"| BAP["baptize.c<br/>C → HolyC source"]
```

## Front end

| File | Job |
|---|---|
| `lexer.c` | Tokens, and a real C preprocessor: `#define` with arguments, `#if` arithmetic, `__has_include`, `-I` and `-idirafter` search paths |
| `parser.c`, `prslib.c`, `prsutil.c` | The AST. HolyC and C share one parser. The language is chosen **per file**, so a HolyC program can `#include` a real C header and get C's integer conversions, declarators and linkage inside it |
| `prsasm.c` | `asm { }` blocks, using hcc's own assembler |
| `cctrl.c` | Compiler state: symbol tables, targets, macros |

The C side covers what real libraries need: typedefs, designated
initialisers, compound literals, bitfields, nested declarators, function
pointer tables, C variadics on the platform ABI, `static` linkage, `_Bool`,
statement expressions, and C's arithmetic conversions. 212 of the 220
programs in the pinned [c-testsuite](https://github.com/c-testsuite/c-testsuite)
corpus pass, and 21 real-world C libraries build and pass their own tests
(`make libs-test`).

## Middle end

`ir.c` lowers the AST to an SSA IR made of blocks, temporaries and phis.
Locals stay memory cells until promotion moves them into registers. On it:

- **`ir-optimise.c`**: constant folding, dead code elimination, branch
  folding, and switch lowering. A switch with more than 8 cases becomes a
  binary search tree. Under `-O` it also turns known indirect calls into
  direct calls and forwards stores through locals whose address never
  escapes.
- **`ir-inliner.c`**: under `-O`, splices small single-block functions
  into their callers.
- **`ir-regalloc.c`**: liveness, then two allocators.
  1. *Promotion* gives locals and parameters a register for life,
     hottest first. A value that never crosses a call takes a free
     caller-saved register at no cost. One that does takes a callee-saved
     register, which the prologue saves.
  2. Under `-O`, promotion builds an interference matrix, so locals whose
     lives never overlap **share** one register. In Lua's interpreter
     loop, 112 short-lived locals share a single register, and the loop's
     stack traffic falls by 70%.
  3. Temporaries get a linear-scan allocator over whatever registers
     promotion left.

## Back end

`aarch64.c` and `x86_64.c` select instructions into the machine layer in
`src/machine/`:

- **MIR**: a small machine IR, with a peephole pass that folds a load
  and its sign or zero extension into one load (`ldr` + `sxtw` → `ldrsw`)
  and drops redundant moves.
- **Encoders**, `enc_arm64.c` and `enc_x86_64.c`: write the instruction
  bytes directly.
- **Object writers**, `macho.c` and `elf.c`: emit relocatable objects
  without an assembler.
- **JIT**, `asm_jit.c`: maps the same bytes into executable memory. That
  is how `hcc -jit` and the REPL run code, as TempleOS ran everything,
  compiled just in time.
- **Disassemblers**, for `Uf("Name");` in the REPL, which is TempleOS's
  `Uf`.

## Tools built on the compiler

- **Baptize** (`baptize.c`, `hcc -baptize`) prints the program hcc
  *parsed* back out as HolyC, so the conversion is exactly what the
  compiler understood. See [baptize.md](baptize.md).
- **Ark** (`src/ark/`) is the package manager, written in HolyC. See
  [ark.md](ark.md).
- **REPL** (`repl.c`), **LSP** (`lsp.c`), the **CFG printer** (`-cfg`)
  and a best-effort HolyC → C **transpiler** (`transpiler.c`).

## Tests

`make check` runs every suite:

| Suite | What it proves |
|---|---|
| `unit-test`, `jit-unit-test`, `-O` | 94 HolyC programs, in AOT, JIT and optimised builds |
| `cdiff-test` | 48 C programs; hcc's output must match clang's byte for byte |
| `interop-test` | hcc and cc objects linked in both directions |
| `corpus-test` | the pinned c-testsuite corpus |
| `libs-test` | 23 C libraries built by Ark and judged against cc (21 pass; btree needs C11 atomics, http-parser a VLA) |
| `baptize-test` | 288 programs converted to HolyC; each must still match cc |
| `ark-test` | the package manager itself |

`make lsp-test` and `make machine-test` cover the LSP and the encoders.

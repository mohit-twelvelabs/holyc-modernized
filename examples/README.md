# Examples

| File | Shows | Run it |
|---|---|---|
| [hello.HC](hello.HC) | the smallest program | `hcc -jit hello.HC` |
| [tour.HC](tour.HC) | classes, inheritance, default arguments, `auto`, `typeof`, `switch`, `try`/`catch` | `hcc -jit tour.HC` |
| [c-interop.HC](c-interop.HC) | `#include` a C header and call libc (`strlen`, `qsort`) from HolyC | `hcc -jit c-interop.HC` |
| [baptize/collatz.c](baptize/collatz.c) | C to convert | `hcc -baptize baptize/collatz.c -o collatz.HC && hcc -jit collatz.HC` |
| [baptize/collatz.HC](baptize/collatz.HC) | what Baptize writes for it | `hcc -jit baptize/collatz.HC` |

| [psalm/](psalm/) | an Ark package: HolyC using the cJSON C library | `cd psalm && ark run .` |

For a package of your own, start with `ark new <name>`. See [../docs/ark.md](../docs/ark.md).

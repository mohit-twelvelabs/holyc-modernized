# Baptize: C to HolyC
`hcc -baptize file.c -o file.HC` converts a C file to HolyC that hcc
compiles and runs with the same result. It prints the program hcc parsed,
not the source text: C's integer conversions become explicit casts, and
`struct`s and `union`s become `class`es and `union`s. Macros, comments,
`enum` and `typedef` names do not survive (their values do).
`#include`d headers stay C, which HolyC can include, and keep their own
names (`s.class` works from HolyC; the C file's own `class` becomes
`class_`). Only the `#include`s of the active `#if` branches are kept.
When the C file `#define`s something before an `#include`, such as
`#define X_IMPLEMENTATION`, those lines go verbatim into a C header beside
the output, `file.baptize.h`, which the HolyC includes. A construct it cannot
express yet is an error naming the line. `src/tests/baptize/run.sh` checks
the output against the C compiler's on 280+ programs, and `ark baptize
--judge` does the same for every package in `covenants/`, a HolyC file
per C file. A header the C file `#include`s after its own code has begun
(zlib's `crc32.h` tables) is converted with that code. It refuses, by
name, a packed `struct` or `union` (HolyC has no packed layout). C code
between two `#include`s lands after both, since the `#include`s stay at
the top; and a `.c` file another file `#include`s stays C. Outside those,
compare a converted program's output with the original's before relying
on it.

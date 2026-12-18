# hcc's C standard headers

`#include <stdio.h>` and friends resolve here when hcc compiles C. They
declare the host C library's functions in plain C; the linker (or the
JIT, through `dlsym`) binds them to the real libc, as every other
`extern "c"` declaration in `tos.HH` is bound.

They are installed to `<prefix>/include/hcc-c/`, a directory no other
compiler searches, so they can never shadow the system's own headers.

What is not here, and why:

- `setjmp.h`, `signal.h`: need compiler support hcc does not have yet.
- `va_list` is hcc's own: a C variadic function compiled by hcc gets
  its arguments the HolyC way (an `argv` array of 8-byte slots), so a
  `va_list` cannot be handed to libc's `vprintf` family.

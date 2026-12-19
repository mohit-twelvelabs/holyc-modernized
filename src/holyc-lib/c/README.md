# hcc's C standard headers

`#include <stdio.h>` and friends resolve here when hcc compiles C. They
declare the host C library's functions in plain C; the linker (or the
JIT, through `dlsym`) binds them to the real libc, as every other
`extern "c"` declaration in `tos.HH` is bound.

They are installed to `<prefix>/include/hcc-c/`, a directory no other
compiler searches, so they can never shadow the system's own headers.

Layouts that differ between platforms (`jmp_buf`, `struct stat`) are
given per platform. Apple's are checked against its C compiler; the
glibc ones for x86_64 and AArch64 are written from glibc's headers and
not yet checked against a Linux C compiler.

What is not here, and why:

- C11's `<stdatomic.h>` and `<threads.h>`: hcc has no atomics.
- the rest of `signal.h`: `sigaction` and the `sigset_t` family; it has
  `signal`, `raise`, `sig_atomic_t` and the common signal numbers.
- `va_list` is the platform's only on Apple AArch64, where a C
  variadic function takes its arguments the C way and a `va_list` can
  be handed to libc's `vprintf` family. On other targets a C variadic
  function compiled by hcc still gets them the HolyC way (an `argv`
  array of 8-byte slots), and `stdio.h` leaves the `v*printf` family
  out.

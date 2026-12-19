/* C reads a header each time it is included; its guards decide what
 * counts. lz4hc.h includes lz4.h a second time, after a #define that
 * turns on a section of it. This file includes itself the same way. */
#ifndef PART_ONE
#define PART_ONE
#include <stdio.h>
static int one(void) { return 1; }
#endif

#ifdef WANT_TWO
#ifndef PART_TWO
#define PART_TWO
#define TWO_API static
#endif
#else
#define WANT_TWO
#include "41_reinclude.c"

TWO_API int two(void) { return 2; }

int main(void) {
    printf("%d %d\n", one(), two());
    return 0;
}
#endif

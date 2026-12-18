/* A header #included after the C file has defined things (a typedef, a
 * function) is converted with the file's code; an extern array a header
 * declares stays the header's; an empty `default:` still compiles; a
 * header macro the file #undefs is undefined in the HolyC too */
#include <stdio.h>
#include "09_decls.h"

typedef unsigned long long word_t;

static word_t twice(word_t w) { return w * 2; }

#include "09_tables.h"

const unsigned char shared[3] = {7, 8, 9};

#undef pick
int pick(int c) {
    int r = 0;
    switch (c) {
    case 1: r = 10; break;
    default:   /* ignored */
        ;
    }
    return r;
}

int main(void) {
    printf("%llu %llu %llu\n", twice(squares[3]), cubes[4],
           (unsigned long long)sizeof cubes / sizeof cubes[0]);
    printf("%d %d %d\n", shared[1], pick(1), pick(2));
    return 0;
}

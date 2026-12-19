/* An enum inside a block, its enumerator defined again in another
 * block: lz4's static assertion, `{ enum { x = 1/(int)(!!(c)) }; }`,
 * used several times in one function. */
#include <stdio.h>

#define STATIC_ASSERT(c) { enum { static_assert_ok = 1 / (int)(!!(c)) }; }

enum { X = 1 };

static int g(void) { STATIC_ASSERT(1); return 2; }

int main(void) {
    STATIC_ASSERT(sizeof(int) >= 4);
    STATIC_ASSERT(sizeof(long) >= sizeof(int));
    { enum { X = 5 }; printf("%d ", X); }
    enum { X = 9, Y };
    printf("%d %d %d\n", X, Y, g());
    return 0;
}

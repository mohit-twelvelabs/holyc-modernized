/* No include guard: C lets assert.h be included again after NDEBUG
 * changes. */
#undef assert
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#include <stdio.h>
#include <stdlib.h>
#ifndef __HCC_ASSERT_FN
#define __HCC_ASSERT_FN
static void __hcc_assert(int ok, const char *expr, const char *file, int line)
{
    if (!ok) {
        fprintf(stderr, "%s:%d: Assertion failed: %s\n", file, line, expr);
        abort();
    }
}
#endif
#define assert(e) __hcc_assert((e) != 0, #e, __FILE__, __LINE__)
#endif

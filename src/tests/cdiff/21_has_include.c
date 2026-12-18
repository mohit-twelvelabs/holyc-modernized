/* #if's __has_include searches like #include; __has_feature and friends
 * take an operand that is not an expression (once a crash in hcc) */
#include <stdio.h>
#if __has_include(<stdio.h>) && __has_include(<stdlib.h>)
#define HAVE_STD 1
#else
#define HAVE_STD 0
#endif
#if __has_include("no_such_header_hcc_zz.h") || __has_include(<no/such_zz.h>)
#define HAVE_NONE 1
#else
#define HAVE_NONE 0
#endif
#if defined(__has_feature) || 1
#if __has_feature(modules)
#define MODS 1
#else
#define MODS 0
#endif
#endif
int main(void) {
    printf("std=%d none=%d modules=%d\n", HAVE_STD, HAVE_NONE, MODS);
    return 0;
}

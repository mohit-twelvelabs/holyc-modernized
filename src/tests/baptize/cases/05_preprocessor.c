/* Directives Baptize must carry over as the C file executed them:
 * only the active branch's includes, and the defines that steer a
 * header. HolyC words keep the meaning of the file that wrote them */
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <string.h>
#endif
#define IMPL05_IMPLEMENTATION
#include "05_impl.h"
#ifdef __HCC__
#include "05_word.HH"
#else
#define WORD05_SZ sizeof(long long)
#endif

#define FIELD class
#define PASTE(x) x##_t
typedef int PASTE(my);
struct S { int FIELD; PASTE(my) I64; };
#define DECL(t, n) t n = 5
#define REAL double
#define SQ(x) ((x) * (x))

int main(void) {
    struct S s = {3, 4};
    DECL(int, reg);
    REAL r = SQ(1.5);
    printf("%d\n", impl05_value());
    printf("%d %d\n", s.class + s.I64, (int)WORD05_SZ);
    printf("%d %g %d\n", reg, r, (int)strlen("baptize"));
    return 0;
}

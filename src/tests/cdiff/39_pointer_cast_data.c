/* An integer cast to a pointer inside a static aggregate is that integer:
 * fe tags its nil object `{{ (void*) (FE_TNIL << 2 | 1) }, { NULL }}`. */
#include <stdio.h>
typedef struct O O;
typedef union { O *o; int (*f)(int); float n; char c; } Value;
struct O { Value car, cdr; };
enum { TNIL = 3 };
static O nil = {{ (void *)(TNIL << 2 | 1) }, { NULL }};
static O pairs[2] = {{{ &nil }, { (void *)5 }}, {{ 0 }, { 0 }}};
int main(void) {
    printf("%d %d %p %d\n", nil.car.c, (int)(long)nil.car.o, (void *)nil.cdr.o,
           pairs[0].car.o == &nil && (long)pairs[0].cdr.o == 5);
    return 0;
}

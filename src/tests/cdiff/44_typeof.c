/* C's typeof (C23) and GNU's __typeof/__typeof__: a type specifier, at file
 * and block scope, in casts and sizeof; the operand is not evaluated.
 * uthash's DECLTYPE(x) is `(__typeof(x))` */
#include <stdio.h>
struct U { int id; };
static int gi = 5;
__typeof__(gi) gj = 6;
typeof(struct U *) gp;
int main(void) {
    struct U a = {7}, *u = NULL;
    void *v = &a;
    u = (__typeof(u))(v);
    printf("%d\n", u->id);
    u = (__typeof(u))v;
    printf("%d\n", u->id);
    __typeof(a) b = a;
    typeof(a.id + 1L) big = 1;
    char arr[10];
    __typeof__(arr) arr2;
    printf("%d %d %d %d %d\n", b.id, (int)sizeof(__typeof__(a)), (int)sizeof(big), (int)sizeof(arr2), gj);
    int calls = 0;
    __typeof(calls++) z = 3;
    gp = &b;
    printf("%d %d %d\n", calls, z, gp->id);
    return 0;
}

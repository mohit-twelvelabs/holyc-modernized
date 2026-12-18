/* sizeof and _Alignof take a unary expression, postfix operators and
 * all: `sizeof a[0]` is the size of a[0], not (sizeof a)[0] */
#include <stdio.h>
struct P { int n; const char *s; char buf[10]; };
static const struct P ps[] = {{1,"a",""},{2,"b",""},{3,"c",""}};
int main(void) {
    int a[7]; long *pp[3]; struct P q, *qp = &q;
    printf("%zu %zu %zu\n", sizeof ps / sizeof ps[0], sizeof a[0], sizeof *pp[1]);
    printf("%zu %zu %zu\n", sizeof q.buf, sizeof qp->buf, sizeof qp->buf[0]);
    printf("%zu %zu %zu\n", sizeof a[0] * 3, sizeof (a)[1] + 1, sizeof(int) * 2);
    printf("%zu %zu\n", _Alignof(int), sizeof -a[0]);
    return 0;
}

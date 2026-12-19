#include <stdio.h>
#include "10_header_types.h"

/* the file's own types: one held by a typedef name only, one unnamed */
typedef struct { int n; } Local;
struct Parser { Buf buff; Dyn dyd; Plain p; Local l; struct { int q; } in; Holder h; };

int ran_check(void);
int main(void) {
    struct Parser s;
    printf("ran %d\n", ran_check());
    int a[2] = {7, 8};
    s.buff.n = 4;
    s.dyd.actvar.arr = a;
    s.dyd.actvar.n = 2;
    s.dyd.gt = 3;
    s.p.w = 9;
    s.l.n = 5;
    s.in.q = 6;
    struct node nd = {11};
    s.h.node = &nd;
    printf("node %d\n", s.h.node->v);
    printf("%d %d %d %d %d %d %d\n", (int)s.buff.n, s.dyd.actvar.arr[1],
           s.dyd.actvar.n, s.dyd.gt, s.p.w, s.l.n, s.in.q);
    return 0;
}

/* an unnamed typedef of the file's met only through a pointer, as
 * lua's RanState is: still defined, since `->` needs it whole */
typedef struct { int s[4]; } Ran;
static int ran_first(Ran *r) { return r->s[0] + r->s[3]; }
static int ran_store[4] = {1, 2, 3, 4};
int ran_check(void) { return ran_first((Ran *)ran_store); }

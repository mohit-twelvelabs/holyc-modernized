/* A union's NAMED members of untagged struct types stay members (lua's
 * CallInfo `u.l` / `u.c`, lz4's `internal_donotuse` through a typedef
 * declared before the union); only an unnamed member is flattened. */
#include <stdio.h>

typedef union FU FU_t;
typedef struct { int a; int b; } Inner;
union FU { char pad[32]; Inner in; };

struct CI {
    int f;
    union {
        struct { const int *pc; int trap; } l;
        struct { int (*k)(int); long old; long ctx; } c;
    } u;
    union {
        int idx;
        struct { unsigned short first, count; };
    };
    short n;
};

static int twice(int x) { return 2 * x; }
static int get(FU_t *p) { Inner *i = &p->in; return i->a + i->b; }

int main(void) {
    FU_t fu;
    fu.in.a = 3; fu.in.b = 4;
    struct CI ci, *p = &ci;
    p->u.c.k = twice; p->u.c.ctx = 5; p->n = 7;
    p->first = 1; p->count = 2;
    printf("%d %zu\n", get(&fu), sizeof(FU_t));
    printf("%d %ld %d %zu %d %d\n", p->u.c.k(4), p->u.c.ctx, p->n,
           sizeof ci, p->first + p->count, p->idx != 0);
    return 0;
}

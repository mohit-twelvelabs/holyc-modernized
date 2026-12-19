/* uthash's four headers: a hash keyed by int and by string, sorting,
 * a doubly linked list, a dynamic array and a growing string */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "uthash.h"
#include "utlist.h"
#include "utarray.h"
#include "utstring.h"

typedef struct { int id; char name[16]; UT_hash_handle hh; } User;
typedef struct Node { int v; struct Node *prev, *next; } Node;

static int by_name(User *a, User *b) { return strcmp(a->name, b->name); }
static int by_v(Node *a, Node *b) { return a->v - b->v; }

int main(void) {
    User *users = NULL, *u, *tmp;
    for (int i = 0; i < 200; i++) {
        u = malloc(sizeof *u);
        u->id = i;
        snprintf(u->name, sizeof u->name, "u%03d", (i * 37) % 200);
        HASH_ADD_INT(users, id, u);
    }
    int id = 42;
    HASH_FIND_INT(users, &id, u);
    printf("count %u find42 %s\n", HASH_COUNT(users), u ? u->name : "-");
    HASH_DEL(users, u); free(u);
    HASH_SORT(users, by_name);
    printf("first %s id %d\n", users->name, users->id);
    HASH_ITER(hh, users, u, tmp) { HASH_DEL(users, u); free(u); }
    printf("after %u\n", HASH_COUNT(users));

    Node *list = NULL, *n, *t;
    for (int i = 0; i < 10; i++) {
        n = malloc(sizeof *n); n->v = (i * 7) % 10;
        DL_APPEND(list, n);
    }
    DL_SORT(list, by_v);
    int c; DL_COUNT(list, n, c);
    printf("list %d:", c);
    DL_FOREACH(list, n) printf(" %d", n->v);
    printf("\n");
    DL_FOREACH_SAFE(list, n, t) { DL_DELETE(list, n); free(n); }

    UT_array *nums;
    utarray_new(nums, &ut_int_icd);
    for (int i = 10; i > 0; i--) utarray_push_back(nums, &i);
    printf("array len %u front %d back %d\n", utarray_len(nums),
           *(int *)utarray_front(nums), *(int *)utarray_back(nums));
    utarray_free(nums);

    UT_string *s;
    utstring_new(s);
    utstring_printf(s, "In the beginning %s", "was");
    utstring_printf(s, " the %s %d", "Word", 1);
    printf("string '%s' %u\n", utstring_body(s), (unsigned)utstring_len(s));
    utstring_free(s);
    return 0;
}

/* `||` and `&&` evaluate left to right and stop early, even when only
 * the right operand is a pointer: `v == NULL || v->parent` must never
 * read through NULL (parson's json_object_set_value). Comparisons keep
 * their operand order, and `n + p` still scales the pointer. Between `?`
 * and `:` a comma is the comma operator (stb_ds's hmfree). */
#include <stdio.h>
#include <stddef.h>

typedef struct V { struct V *parent; } V;

static int calls;
static int tick(int r) { calls++; return r; }

static int reject(void *o, const char *name, V *value) {
    if (!o || !name || !value || value->parent) return -1;
    return 1;
}
static int reject_eq(V *value) {
    if (value == NULL || value->parent) return -1;
    return 1;
}
static int accept_and(V *value) {
    return tick(0) && value->parent;
}

int main(void) {
    V v = { NULL }, child = { &v };
    int a[4] = { 1, 2, 3, 4 };
    int *p = a + 1;
    long n = 2;
    printf("%d %d %d %d\n", reject(&v, "a", NULL), reject(&v, "a", &v),
           reject(NULL, "a", NULL), reject(&v, "a", &child));
    printf("%d %d %d\n", reject_eq(NULL), reject_eq(&v), reject_eq(&child));
    int r = accept_and(NULL); /* before reading calls: argument order is unspecified */
    printf("%d %d\n", r, calls);
    printf("%d %d %d\n", *(n + p), 1 < p - a, (long)(a + 3 - p));
    int c0 = calls, t = 1 ? tick(1), 3 : 4, u = 0 ? 5 : (tick(1), 6);
    printf("%d %d %d\n", t, u, calls - c0);
    return 0;
}

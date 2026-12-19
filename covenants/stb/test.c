/* stb_ds: dynamic arrays, hash maps and string hash maps. Keys are
 * lvalues: without GNU C, stb_ds takes a key's address with `&(key)`. */
#include <stdio.h>
#include <string.h>
#define STB_DS_IMPLEMENTATION
#include "stb_ds.h"

typedef struct { int key; double value; } Pair;
typedef struct { char *key; int value; } Word;

int main(void) {
    int *a = NULL;
    for (int i = 0; i < 100; i++) arrput(a, i * i);
    arrdel(a, 0);
    arrins(a, 3, -1);
    printf("arr len %d first %d a[3] %d last %d pop %d\n",
           (int)arrlen(a), a[0], a[3], arrlast(a), arrpop(a));
    arrfree(a);

    Pair *h = NULL;
    for (int i = 0; i < 500; i++) { int k = i * 7; hmput(h, k, i / 2.0); }
    int k14 = 14, k21 = 21, kmiss = 999999;
    hmdel(h, k14);
    printf("hm len %d get(21) %.1f has(14) %d default %.1f\n",
           (int)hmlen(h), hmget(h, k21), hmgeti(h, k14) >= 0, hmget(h, kmiss));
    hmfree(h);

    Word *w = NULL;
    sh_new_strdup(w);
    const char *text[] = { "in", "the", "beginning", "the", "word", "the", "in" };
    for (int i = 0; i < 7; i++) shput(w, text[i], shget(w, text[i]) + 1);
    printf("sh len %d the=%d in=%d word=%d\n", (int)shlen(w),
           shget(w, "the"), shget(w, "in"), shget(w, "word"));
    shfree(w);

    return 0;
}

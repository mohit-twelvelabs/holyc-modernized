/* A signed value cast to a 64-bit unsigned type keeps its sign bits:
 * `(size_t)-1` is all ones, not 0xffffffff. parson marks empty hash
 * cells with it and compares against it to stop probing. */
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>

#define INVALID ((size_t)-1)

static size_t g = (size_t)-1;
static unsigned long long h = (unsigned long long)(0 - 1);
static int narrowed = (unsigned char)300 + (signed char)200;
enum { E = (unsigned char)511 };

static size_t probe(const size_t *cells, size_t cap, size_t start) {
    for (size_t i = 0; i < cap; i++) {
        size_t ix = (start + i) & (cap - 1);
        if (cells[ix] == INVALID) return ix;
    }
    return INVALID;
}

int main(void) {
    size_t *cells = malloc(8 * sizeof(size_t));
    for (int i = 0; i < 8; i++) cells[i] = INVALID;
    cells[3] = 0; cells[4] = 1;
    int m = -1;
    signed char sc = -2;
    short sh = -3;
    size_t a = (size_t)-1, b = (size_t)m, c; c = (size_t)sc;
    unsigned long d = (unsigned long)sh;
    printf("%zu %d\n", probe(cells, 8, 3), probe(cells, 8, 3) != INVALID);
    printf("%zx %zx %zx %lx %zx %llx %d\n", a, b, c, d, g, h, g == INVALID);
    printf("%d %d\n", narrowed, E);
    free(cells);
    return 0;
}

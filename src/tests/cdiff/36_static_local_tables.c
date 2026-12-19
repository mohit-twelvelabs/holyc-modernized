/* A function-scope static initialised from the statics declared before
 * it (md4c's case-folding tables, FOLD_MAP_LIST of FOLD_MAP_1...). */
#include <stdio.h>
static int f(int k) {
    static const unsigned A[] = { 1, 2, 3 };
    static const unsigned B[] = { 7, 8 };
    static const struct { const unsigned *map; size_t n; } L[] = {
        { A, sizeof(A) / sizeof(A[0]) },
        { B, sizeof(B) / sizeof(B[0]) },
    };
    static const unsigned *P = B;
    return (int)(L[k].map[0] + L[k].n * 100 + P[1] * 1000);
}
int main(void) { printf("%d %d\n", f(0), f(1)); return 0; }

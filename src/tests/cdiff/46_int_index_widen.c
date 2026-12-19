/* An `int` local used as an array index is widened to 64 bits, which
 * hcc -O reads straight from the local's register: the index must be
 * right next to rewrites of the local and when it is negative. Also an
 * `int` switch with negative cases, big enough to be tested as a tree,
 * on a function's `int` result. */
#include <stdio.h>

static long tbl[64];

static long pick(int k, int n) {
    long s = 0;
    for (int i = 0; i < n; i++) {
        int j = (k + i) & 63;
        long t = j;          /* widened j ... */
        j = 63 - j;          /* ... then j rewritten ... */
        s += tbl[t] * 3 + tbl[j]; /* ... t must be the old j */
    }
    return s;
}

static long neg_index(long *mid, int lo, int hi) {
    long s = 0;
    for (int i = lo; i <= hi; i++) s = s * 7 + mid[i];
    return s;
}

static int mk(int x) { return x * 3 - 20; }

static int sw(int v) {
    switch (v) {
    case -20: return 1; case -17: return 2; case -14: return 3;
    case -11: return 4; case -8: return 5;  case -5: return 6;
    case -2: return 7;  case 1: return 8;   case 4: return 9;
    case 7: return 10;  case 100 ... 120: return 11;
    default: return 0;
    }
}

int main(void) {
    for (int i = 0; i < 64; i++) tbl[i] = i * i - 5 * i;
    printf("pick %ld %ld\n", pick(3, 200), pick(60, 9));
    printf("neg %ld\n", neg_index(tbl + 32, -32, 31));
    long s = 0;
    for (int x = -5; x < 50; x++) s = s * 13 + sw(mk(x));
    printf("sw %ld %d %d\n", s, sw(-21), sw(-2147483647 - 1));
    return 0;
}

/* A frame far bigger than the 256 bytes x29 reaches in one instruction,
 * with more values live across calls than there are callee-saved
 * registers - so many of them live in slots deep in the frame, which
 * hcc addresses from sp. Every width and both register files, signed
 * values for the sign-extending loads, read back after calls. */
#include <stdio.h>

static volatile int sink;
static int bump(int x) { sink += x; return x + 1; }

static double deep(int seed) {
    char pad[3000];
    for (int i = 0; i < 3000; i++) pad[i] = (char)(i * seed);
    signed char c1 = (signed char)(-seed), c2 = (signed char)(seed * 3);
    short s1 = (short)(-seed * 300), s2 = (short)(seed * 211);
    int i1 = -seed * 70001, i2 = seed * 9973, i3 = -seed * 13;
    long l1 = -(long)seed * 100000007L, l2 = (long)seed << 40;
    float f1 = -1.5f * seed, f2 = 0.25f * seed;
    double d1 = -3.75 * seed, d2 = 1e10 / seed, d3 = seed * 0.125;
    unsigned u1 = 4000000000u - seed;
    unsigned short us = (unsigned short)(60000 + seed);
    for (int r = 0; r < 3; r++) {
        c1 = (signed char)bump(c1); c2 = (signed char)bump(c2);
        s1 = (short)bump(s1); s2 = (short)bump(s2);
        i1 = bump(i1); i2 = bump(i2); i3 = bump(i3);
        l1 += bump(r); l2 -= bump(r);
        f1 += (float)bump(r); f2 -= (float)bump(r);
        d1 *= 1.5; d2 /= 3.0; d3 += bump(r);
        u1 += (unsigned)bump(r); us = (unsigned short)(us + bump(r));
    }
    long padsum = 0;
    for (int i = 0; i < 3000; i += 7) padsum += pad[i];
    printf("%d %d %d %d %d %d %d\n", c1, c2, s1, s2, i1, i2, i3);
    printf("%ld %ld %u %u %ld\n", l1, l2, u1, us, padsum);
    return f1 + f2 + d1 + d2 + d3;
}

int main(void) {
    printf("%.6f\n", deep(3));
    printf("%.6f\n", deep(-7));
    return 0;
}

/* Locals whose lives never overlap share one register under -O. These
 * functions have far more such locals than there are free registers,
 * so sharing has to happen, and each shape is one where a careless
 * interference test would let two live values meet in one register:
 *
 *   - an interpreter loop: two short locals per case, none live across
 *     the dispatch, all but a few sharing;
 *   - a parameter that is dead on entry (written before it is read),
 *     next to one that is live: the prologue writes both homes;
 *   - a local read on some path before any write (its value is whatever
 *     the slot or register held) next to one that is written;
 *   - a value defined from another in one instruction, the two reading
 *     and writing the same register;
 *   - narrow locals, whose widened reads may borrow their register. */
#include <stdio.h>

static unsigned long run(const unsigned char *code, int n, unsigned long acc) {
    for (int pc = 0; pc < n; pc++) {
        switch (code[pc]) {
        case 0: { unsigned long a = acc * 3, b = a ^ 0x55; acc = a + b; break; }
        case 1: { unsigned long a = acc + 7, b = a * a; acc = b - a; break; }
        case 2: { unsigned long a = acc >> 2, b = a | 0x100; acc = b + a; break; }
        case 3: { unsigned long a = acc - 11, b = a << 3; acc = a ^ b; break; }
        case 4: { unsigned long a = acc & 0xffff, b = a + 99; acc = acc + a * b; break; }
        case 5: { unsigned long a = acc / 3, b = acc % 5; acc = a + b + 1; break; }
        case 6: { unsigned long a = ~acc, b = -a; acc = a + b * 2; break; }
        case 7: { unsigned long a = acc * 31, b = a + acc; acc = b ^ (a >> 5); break; }
        case 8: { unsigned long a = acc + pc, b = a * pc; acc = a - b; break; }
        case 9: { unsigned long a = acc ^ (acc >> 7), b = a * 13; acc = b + 3; break; }
        case 10: { unsigned long a = acc + 1, b = a + 2, c = b + 3; acc = a * b - c; break; }
        case 11: { unsigned long a = acc - pc, b = a & 0xff; acc = acc + b; break; }
        case 12: { unsigned long a = acc * 5, b = a / 7; acc = a - b; break; }
        case 13: { unsigned long a = acc | 1, b = a * a; acc = b % 1000003; break; }
        case 14: { unsigned long a = acc << 1, b = a >> 3; acc = a ^ b; break; }
        case 15: { unsigned long a = acc + 1000, b = a - 500; acc = a + b; break; }
        default: { unsigned long a = acc, b = code[pc]; acc = a * 2 + b; break; }
        }
        acc &= 0xffffffffffffUL;
    }
    return acc;
}

/* `p` is dead on entry; `q` is live until `s` is done with it. */
static long dead_param_second(long q, long p) {
    long s = q * 3;
    s += q;
    s ^= q;
    p = s + 1;
    return p * 2 + p;
}

static long dead_param_first(long p, long q) {
    long s = q * 5;
    s -= q;
    s |= q;
    p = s - 1;
    return p * 3 - p;
}

/* The same with the live parameters read inside a loop, so that they
 * are promoted rather than read where they arrived, and `p` hot enough
 * to be promoted too. The prologue moves parameters in order, so the
 * dead one comes last: its move is the one that would land on a live
 * parameter sharing its register. */
static long dead_param_loop_second(int n, long q, long p) {
    long s = 0;
    while (n-- > 0) s += q * n + (n ^ 3) + (n >> 1) - (n & 7) + n + (n | 2);
    p = s + 1;
    return p * 2 + (p ^ 5) + (p >> 1) - p * p + (p | 9);
}

static long dead_param_loop_first(long q, int n, long p) {
    long s = 0;
    while (n-- > 0) s += q * n - (n ^ 3) + (n >> 2) - (n | 7) + n - (n & 2);
    p = s - 1;
    return p * 3 + (p ^ 6) + (p >> 2) - p * p + (p & 9);
}

/* `x` is read before it is written on the first trip round the loop
 * (it is zero then: assigned before the loop on every path that reads
 * it), while `y` comes and goes inside the body. */
static long carried(int n) {
    long x = 0, total = 0;
    for (int i = 0; i < n; i++) {
        long y = i * 7 + x;
        long z = y ^ (y >> 2);
        total += z;
        x = total & 0xff;
    }
    return total + x;
}

/* `b` is defined from `a`, then `a` is never read again: they may share
 * a register, and the one instruction reads it and writes it. */
static long chain(long a) {
    long b = a * 3 + 1;
    long c = b * b - a;
    long d = c ^ b;
    long e = d + c;
    return e;
}

static int narrow(int seed) {
    short s = (short)(seed * 1000);
    long w = s;          /* widened read of s */
    signed char c = (signed char)(seed * 77);
    long v = c;          /* widened read of c */
    unsigned short u = (unsigned short)(seed * 4000);
    long x = u;
    short t = (short)(w + v);
    long y = t;
    return (int)(w + v + x + y);
}

int main(void) {
    unsigned char code[64];
    for (int i = 0; i < 64; i++) code[i] = (unsigned char)((i * 7 + 3) % 18);
    printf("run %lu %lu\n", run(code, 64, 1), run(code + 5, 40, 12345));
    printf("dead %ld %ld %ld %ld\n", dead_param_second(5, 0),
           dead_param_second(-9, 77), dead_param_first(0, 6),
           dead_param_first(123, -4));
    printf("dead loop %ld %ld %ld %ld\n", dead_param_loop_second(4, 5, 0),
           dead_param_loop_second(10, -9, 77), dead_param_loop_first(6, 4, 0),
           dead_param_loop_first(-4, 10, 123));
    printf("carried %ld %ld\n", carried(10), carried(1000));
    printf("chain %ld %ld\n", chain(3), chain(-1000));
    printf("narrow %d %d %d\n", narrow(1), narrow(-3), narrow(40));
    return 0;
}

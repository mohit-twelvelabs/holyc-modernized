/* Switches with many cases, which hcc tests as a tree of compares:
 * signed, unsigned, char, ranges, default written in the middle,
 * fallthrough, and values beyond every case on both sides. */
#include <stdio.h>

static int sgn(long x) {
    switch (x) {
    case -100: return 1;
    case -7:   return 2;
    case -1:   return 3;
    case 0:    return 4;
    case 3:    return 5;
    case 9:    return 6;
    case 10:   return 7;
    case 40:   return 8;
    case 41:   return 9;
    case 1000000: return 10;
    default:   return -1;
    }
}

static int uns(unsigned int x) {
    int r = 0;
    switch (x) {
    case 1: r += 1;
    case 2: r += 2; break;
    case 5: r += 5; break;
    default: r = 99;
    case 6: r += 6; break;
    case 8: r += 8; break;
    case 13: r += 13; break;
    case 17: r += 17;
    case 19: r += 19; break;
    case 23: r += 23; break;
    case 2000000000u: r += 20; break;
    }
    return r;
}

static int rng(int x) {
    switch (x) {
    case 0 ... 9:    return 1;
    case 10:         return 2;
    case 11 ... 20:  return 3;
    case 30 ... 39:  return 4;
    case 50:         return 5;
    case 60 ... 61:  return 6;
    case 70:         return 8;
    case 72 ... 79:  return 9;
    case 100 ... 200: return 7;
    }
    return 0;
}

static int chr(char c) {
    switch (c) {
    case 'a': return 1; case 'e': return 2; case 'i': return 3;
    case 'o': return 4; case 'u': return 5; case 'y': return 6;
    case '0' ... '9': return 7;
    case 'A' ... 'Z': return 8; case '_': return 9; case '-': return 10;
    default: return 0;
    }
}

static int big(unsigned long x) {
    switch (x) {
    case 1: return 1; case 2: return 2; case 3: return 3;
    case 4: return 4; case 5: return 5;
    case 0x7ffffffffffffffful: return 7; case 900: return 8; case 77: return 9;
    case 0x8000000000000000ul: return 6;
    default: return 0;
    }
}

int main(void) {
    long s = 0;
    for (long i = -200; i <= 1000010; i += (i < 300 ? 1 : 99991))
        s = s * 31 + sgn(i) + 7;
    printf("sgn %ld %d %d\n", s, sgn(1000000), sgn(-100));
    s = 0;
    for (unsigned int i = 0; i < 40; i++) s = s * 31 + uns(i);
    printf("uns %ld %d %d %d\n", s, uns(2000000000u), uns(4000000000u),
           uns(0xffffffffu));
    s = 0;
    for (int i = -5; i < 250; i++) s = s * 31 + rng(i);
    printf("rng %ld\n", s);
    s = 0;
    for (int i = 0; i < 128; i++) s = s * 31 + chr((char)i);
    printf("chr %ld\n", s);
    printf("big %d %d %d %d %d %d\n", big(3), big(0x8000000000000000ul),
           big(0xfffffffffffffffful), big(7), big(0x7ffffffffffffffful),
           big(900));
    return 0;
}

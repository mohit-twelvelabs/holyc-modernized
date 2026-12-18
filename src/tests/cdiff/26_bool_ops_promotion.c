/* _Bool under arithmetic, ++/--, compound assignment through fields,
 * pointers and elements; unary -/+ promote narrow operands to int */
#include <stdio.h>
#include <stdbool.h>
struct F { bool on; int k; };
static bool flip(bool *p) { return !*p; }
int main(void) {
    bool a = 1, c = 1, g = 0, h = 1;
    bool r = a + c; bool n = -a; bool sh = a << 1; bool inc = a; inc++;
    bool dec = 0; dec--; bool pre = 0; int pv = ++pre; bool post = 0; int ov = post++;
    bool d2 = 1; --d2;
    g += 256; h *= 2;
    struct F s = {0, 3}; struct F *ps = &s; s.on |= 6; ps->on += 2; ps->on++;
    bool arr[3] = {0}; int i = 1; arr[i] |= 4; arr[2]++;
    int sum = a + c;
    printf("%d %d %d %d %d %d %d %d %d %d\n", r, n, sh, inc, dec, g, h, s.on, ps->on, sum);
    printf("%d %d %d %d %d %d %d %d %d\n", pre, pv, post, ov, d2, arr[1], arr[2], flip(&a), -(int)a);
    unsigned char uc = 200; signed char sc = -5; short sh2 = -300;
    printf("%d %d %d %d\n", -uc, -sc, -sh2, +uc);
    return 0;
}

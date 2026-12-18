#include <stdio.h>
#include "abi.h"
static long mycb(S24 s, D3 d) { return sum24(s) + (long)sumd3(d); }
int main(void)
{
  S4 a = mk4(7); S16 b = mk16(1, 2); S24 c = mk24(3, 4, 5); Mixed m = mkmix('A', 9, 8);
  F2 f = mkf2(1.5f, 2.5f); D3 d = mkd3(1, 2, 3); F4 q = mkf4(1, 2, 3, 4); Big g = mkbig("abcde");
  printf("%d %ld %ld %ld %ld %ld %ld %ld\n", a.a, b.a, b.b, c.a, c.c, (long)m.c, m.l, (long)m.i);
  printf("%g %g %g %g %g %c%c\n", f.x, f.y, d.z, q.x, q.w, g.s[0], g.s[39]);
  printf("%ld %ld %ld %ld\n", sum4(a), sum16(b), sum24(c), summix(m));
  printf("%g %g %g %ld\n", sumf2(f), sumd3(d), sumf4(q), bigsum(g));
  printf("%ld %ld\n", many(1, b, 2.75, c, f, 3), cb(mycb, c, d));
  return 0;
}

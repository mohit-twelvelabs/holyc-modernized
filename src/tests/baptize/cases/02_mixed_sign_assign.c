/* Compound assignment where C converts both sides to a common type
 * first: unsigned wins over int, and the result narrows back */
#include <stdio.h>

int main(void)
{
  int a = -7; unsigned u = 2;
  a /= u;            /* (unsigned)-7 / 2, back to int */
  int b = -7; b %= u;
  unsigned c = 7; int m = -2;
  c /= m;            /* 7 / (unsigned)-2 */
  short s = -300; unsigned char uc = 7;
  s %= uc;           /* both promote to int */
  long l = -9; unsigned int ui = 4;
  l /= ui;           /* long holds every unsigned int: signed */
  unsigned char k = 250; k += 10;
  signed char sc = 100; sc *= 3;
  printf("%d %d %u %d %ld %u %d\n", a, b, c, s, l, k, sc);
  return 0;
}

/* Casts in the constant initialisers of global aggregates: each element
 * is written out as static data, so the cast has to be folded */
#include <stdio.h>

struct f1 { float a; };
struct mix { float a; double b; int c; };
struct f1 g1 = { (float)11.1 };
struct f1 g2 = { .a = (float)-2.5 };
struct mix g3 = { (float)1.25, (double)(float)3.3, (int)7.9 };
float fa[3] = { (float)0.1, (float)2, -(float)4.5 };
double da[2] = { (double)(float)0.1, (double)3 };

int main(void)
{
  printf("%.2f %.2f\n", g1.a, g2.a);
  printf("%.2f %.6f %d\n", g3.a, g3.b, g3.c);
  printf("%.6f %.2f %.2f\n", fa[0], fa[1], fa[2]);
  printf("%.10f %.2f\n", da[0], da[1]);
  return 0;
}

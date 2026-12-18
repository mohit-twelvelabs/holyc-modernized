#include "testhelper.HC"

/* C syntax HolyC takes where its own has none, and the HolyC idioms
 * that must still mean what they meant */

I64 Add1(I64 a) { return a + 1; }
I64 Dbl(I64 a) { return a * 2; }
I64 (*Pick(I64 i))(I64) { if (i) return &Dbl; return &Add1; }
I64 Apply(I64 (**fp)(I64), I64 v) { return (*fp)(v); }
I64 Defaults(I64 a = 1, I64 b = 2) { return a * 10 + b; }
class Grid { I32 (*rows)[3]; };
I32 g[2][3] = {{1, 2, 3}, {4, 5, 6}};
I32 (*grows)[3] = g;
I64 (*ftab[2])(I64) = {&Add1, &Dbl};

I32 Main()
{
  "Test - C declarators, calls through values, (a, b), labelled bodies: ";
  I64 correct = 0;
  I32 (*rows)[3] = g;
  I64 (*fp)(I64) = &Dbl;
  static I32 (*sp)[3];
  Grid gr;
  I64 i = 3, n = 0, x = 5;

  sp = g; gr.rows = g;
  if (Pick(0)(5) == 6) correct++;
  if (Apply(&fp, 10) == 20) correct++;
  if (rows[1][2] == 6 && grows[0][1] == 2 && sp[1][0] == 4) correct++;
  if (gr.rows[1][1] == 5) correct++;
  if (ftab[1](7) == 14 && (*fp)(3) == 6) correct++;
  if (sizeof(I32 (*)[3]) == 8) correct++;
  if ((x, x + 1) == 6) correct++;
  while (i--)
    again: n++;
  if (n == 3) correct++;
  /* HolyC as before */
  if (Defaults(, 7) == 17 && Defaults(3) == 32) correct++;
  F64 y = x(F64) / 2;
  if (y == 2.5 && (y)(I64) == 2) correct++;

  PrintResult(correct, 10);
  return 0;
}

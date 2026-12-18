#include "testhelper.HC"

/* `cond ? a : b` - C's conditional operator */

I64 TAbs(I64 x) { return x < 0 ? -x : x; }
F64 Half(I64 x) { return x > 0 ? x / 2.0 : 0; }
U8 *Sign(I64 x) { return x < 0 ? "neg" : x == 0 ? "zero" : "pos"; }

I64 calls = 0;
I64 Bump() { calls++; return calls; }

I32 Main()
{
  I64 correct = 0, tests = 0, x = 3, y;
  U8 *p = NULL;
  "Test - ternary: ";

  y = x > 2 ? 10 : 20;
  tests++; if (y == 10) correct++;
  tests++; if (TAbs(-5) == 5 && TAbs(4) == 4) correct++;
  tests++; if (Half(3) == 1.5 && Half(-1) == 0.0) correct++;
  tests++; if (!StrCmp(Sign(-2), "neg") && !StrCmp(Sign(0), "zero") && !StrCmp(Sign(9), "pos")) correct++;
  /* only the chosen arm runs */
  y = 1 ? Bump() : Bump() + 100;
  tests++; if (calls == 1 && y == 1) correct++;
  tests++; if ((p ? 1 : 2) == 2) correct++;
  tests++; if ((x && 0 ? 1 : x || 0 ? 2 : 3) == 2) correct++;
  x = 0;
  x += x == 0 ? 7 : 1;
  tests++; if (x == 7) correct++;

  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

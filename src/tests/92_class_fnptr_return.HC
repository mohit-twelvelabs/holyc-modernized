#include "testhelper.HC"

/* A function whose return is a pointer to a function returning a class
 * by value: `M (*Pick(I64 w))(I64 x)`. The class's name before `(*`
 * starts a declarator, not a call, as in lz4hc's
 * select_searchDict_function */

class M { I64 a, b; };
M Mk(I64 x) { M m; m.a = x; m.b = x * 3; return m; }
M Mk2(I64 x) { M m; m.a = -x; m.b = x; return m; }
static M (*Pick(I64 which))(I64 x);
static M (*Pick(I64 which))(I64 x)
{
  if (which) return &Mk2;
  return &Mk;
}

I32 Main()
{
  I64 correct = 0, tests = 0;
  "Test - a class's name before (* declares: ";
  M r = Pick(0)(5);
  M q = Pick(1)(5);
  tests++; if (r.a == 5 && r.b == 15) correct++;
  tests++; if (q.a == -5 && q.b == 5) correct++;
  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

#include "testhelper.HC"

/* TempleOS's power operator `a ` b`, binding tighter than `*`: on two
 * integers an integer, otherwise an F64. And `reg` with no register
 * named, `I64 reg i`, which lets the compiler pick (it does anyway). */

I64 Sum(I64 reg n)
{
  I64 reg i, reg total = 0;
  for (i = 1; i <= n; i++) total += i;
  return total;
}

I32 Main()
{
  I64 correct = 0, tests = 0;
  "Test - power operator and reg: ";
  I64 two = 2, ten = 10;
  tests++; if (two ` ten == 1024) correct++;
  tests++; if (3 * 2 ` 3 == 24) correct++;      /* 3 * (2 ` 3) */
  tests++; if (2 ` 3 ` 2 == 64) correct++;      /* (2 ` 3) ` 2 */
  tests++; if (-2 ` 3 == -8 && 5 ` 0 == 1) correct++;
  tests++; if (2 ` -1 == 0 && 1 ` -5 == 1 && -1 ` -3 == -1) correct++;
  F64 r = 2.0 ` 0.5;
  tests++; if (r > 1.41421 && r < 1.41422) correct++;
  tests++; if (10 ` 2.0 == 100.0) correct++;
  tests++; if (Sum(10) == 55) correct++;
  I64 reg R15 pinned = 7;
  tests++; if (pinned == 7) correct++;
  PrintResult(correct, tests);
  return 0;
}

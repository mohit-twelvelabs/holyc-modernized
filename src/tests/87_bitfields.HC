#include "testhelper.HC"

/* C bitfields: `T name : width`. Layout follows the SysV/AAPCS64 rule
 * (a field goes in the current unit of its type if it fits), `: 0`
 * starts a new unit, unnamed fields pad. Reads sign-extend signed
 * fields; writes leave the neighbouring bits alone. */

struct BfA { unsigned a:3; unsigned b:5; int c:4; unsigned d:20; };
struct BfB { char x; int f:7; char y; };
struct BfC { unsigned long long lo:40; unsigned long long hi:24; };
struct BfD { unsigned short p:4; unsigned short :0; unsigned short q:4; };
struct BfE { int a:3; int :5; int b:3; };
struct BfF { unsigned char flag:1; unsigned int big:31; };

struct BfA bf_ga = {5, 17, -3, 1000};
struct BfC bf_gc = {.hi = 0xABCDEF, .lo = 0x123456789A};

int BfId(int x) { return x; }

I32 Main()
{
  I64 correct = 0, tests = 0, i;
  "====\n";
  "Bitfields\n";

  struct BfA a = {1, 2, 3, 4};
  struct BfA *p = &a;
  struct BfB b;
  struct BfF f = {.big = 123456, .flag = 1};
  struct BfA dyn = {BfId(6), BfId(9), BfId(-2), 77};
  struct BfA arr[3];

  b.x = 1; b.f = -10; b.y = 2;
  for (i = 0; i < 3; i++) { arr[i].a = i + 1; arr[i].c = -i; }

  tests++; if (sizeof(struct BfA) == 4 && sizeof(struct BfB) == 4 && sizeof(struct BfC) == 8) correct++;
  tests++; if (sizeof(struct BfD) == 4 && sizeof(struct BfE) == 4 && sizeof(struct BfF) == 4) correct++;
  tests++; if (a.a == 1 && a.b == 2 && a.c == 3 && a.d == 4) correct++;
  tests++; if (*(U32 *)&a == 0x4311) correct++;

  a.a = 9; a.b += 30; a.c = -8; a.d++; ++a.d;
  tests++; if (a.a == 1 && a.b == 0 && a.c == -8 && a.d == 6) correct++;
  tests++; if (b.x == 1 && b.f == -10 && b.y == 2) correct++;
  tests++; if (bf_ga.a == 5 && bf_ga.b == 17 && bf_ga.c == -3 && bf_ga.d == 1000) correct++;
  tests++; if (bf_gc.lo == 0x123456789A && bf_gc.hi == 0xABCDEF) correct++;
  tests++; if (f.flag == 1 && f.big == 123456) correct++;
  tests++; if (dyn.a == 6 && dyn.b == 9 && dyn.c == -2 && dyn.d == 77) correct++;

  p->d = p->d * 2; p->c -= 1;
  tests++; if (a.d == 12 && a.c == 7 && a.a == 1) correct++;
  tests++; if (arr[0].a + arr[1].a + arr[2].a == 6 && arr[2].c == -2) correct++;
  tests++; if (a.d * 2 == 24 && 2 * a.d == 24 && a.d + 0 == 12) correct++;

  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

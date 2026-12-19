#include "testhelper.HC"

/* TempleOS syntax hcc was missing:
 *  - sub-switches: `start:` code runs before each case up to `end:`,
 *    and their `break` runs the `end:` code (a `break` out of a `try`
 *    there still pops the catch frame)
 *  - `case 4...7:` written without spaces
 *  - an integer's parts as members: `x.u8[1]`, `x.i32[0]`, `x.u64`
 *  - `lastclass`: a default value naming the previous argument's type */

U8 sub_out[64];
I64 sub_len;
U0 Put(U8 *s) { while (*s) sub_out[sub_len++] = *s++; sub_out[sub_len] = 0; }

U0 Sub(I64 i)
{
  switch (i) {
    case 0: Put("0"); break;
    start:
      Put("[");
      case 1: Put("1"); break;
      case 2: Put("2");
      case 3...5: Put("R"); break;
      case 6: try { Put("T"); break; } catch { Put("!"); } break;
    end:
      Put("]");
      break;
    case 7: Put("7"); break;
    default: Put("d");
  }
}

class CPoint { I64 x, y; };
U8 *Cls(U8 *d, U8 *cls=lastclass) { d = d; return cls; }
U8 *Cls2(I64 a, U8 *c1=lastclass, U8 *c2=lastclass) { a = a; c2 = c2; return c1; }

I32 Main()
{
  I64 correct = 0, tests = 0, i;
  "Test - TempleOS sub-switch, ranges, integer parts, lastclass: ";

  sub_len = 0;
  for (i = 0; i < 9; i++) Sub(i);
  tests++; if (!StrCmp(sub_out, "0[1][2R][R][R][R][T]7d")) correct++;
  /* the catch frame popped by the `break` in the `try` is gone */
  I64 caught = 0;
  try { throw('x'); } catch { caught = 1; }
  tests++; if (caught) correct++;

  I64 x = 0x1122334455667788;
  tests++; if (x.u8[0] == 0x88 && x.u8[7] == 0x11) correct++;
  tests++; if (x.u16[1] == 0x5566 && x.u32[1] == 0x11223344) correct++;
  x.u8[0] = 0xFF;
  tests++; if (x == 0x11223344556677FF && x.i8[0] == -1) correct++;
  I64 r = 7; r.i32[1] = -1;
  tests++; if (r == 0xFFFFFFFF00000007 && r.u64 == r) correct++;
  CPoint p; p.x = 0x0102;
  tests++; if (p.x.u8[1] == 1) correct++;
  I64 sum = 0;
  for (i = 0; i < 8; i++) sum += x.u8[i];
  tests++; if (sum == 0x11+0x22+0x33+0x44+0x55+0x66+0x77+0xFF) correct++;

  I64 n; F64 f; CPoint *pp = &p;
  tests++; if (!StrCmp(Cls(&p), "CPoint") && !StrCmp(Cls(pp), "CPoint")) correct++;
  tests++; if (!StrCmp(Cls(&n), "I64") && !StrCmp(Cls(&f), "F64")) correct++;
  tests++; if (!StrCmp(Cls(&p, "Mine"), "Mine")) correct++;
  tests++; if (!StrCmp(Cls2(1), "I64")) correct++;

  PrintResult(correct, tests);
  return 0;
}

#include "testhelper.HC"

/* C99 initialisers: designators (`.field =`, `[i] =`), short lists
 * that zero the rest, and compound literals `(T){...}`. Globals and
 * locals take different paths (data section vs stores) so both are
 * checked, as are mixed-width classes where a field sits past padding. */

class InitP { I64 x; I64 y; I64 z; };
class InitQ { I32 a; U8 b; F64 c; };
class InitLine { InitP a; InitP b; };
union InitU { I64 i; F64 d; };

InitP init_gp = {.z = 3};
I64 init_ga[4] = {[2] = 5};
I64 init_gb[6] = {1, 2};
InitQ init_gq = {.c = 2.5, .a = -1};
InitQ init_gq2 = {-1, 7, 2.5};
InitU init_gu = {.d = 1.5};

I64 InitSumV(InitP p) { return p.x + p.y + p.z; }
I64 InitSumP(InitP *p) { return p->x + p->y + p->z; }

I32 Main()
{
  I64 correct = 0, tests = 0, i, t = 0;
  "====\n";
  "Initialisers\n";

  InitP p = {.y = 2, .x = 1};
  I64 a[5] = {[3] = 7, [0] = 1, 9};
  InitU u = {.d = 1.5};
  InitU u2 = {.d = 2.0, .i = 4};
  InitLine l = {.b = {.z = 6}, .a = {1, 2, 3}};
  I64 b[] = {[4] = 1};
  I64 c[3] = {1};
  I64 m[2][3] = {[1] = {[2] = 9}};
  InitQ q = {.b = 200};

  for (i = 0; i < 3; i++) {
    InitP *r = &(InitP){.x = i};
    r->y += 10;
    t += r->x + r->y;
  }
  InitP *pq = &(InitP){.z = 10};
  I64 *arr = (I64[]){4, 5, 6};
  InitP asg;
  asg = (InitP){.y = 7};

  tests++; if (p.x == 1 && p.y == 2 && p.z == 0) correct++;
  tests++; if (a[0] == 1 && a[1] == 9 && a[2] == 0 && a[3] == 7 && a[4] == 0) correct++;
  tests++; if (u.d == 1.5 && u2.i == 4) correct++;
  tests++; if (l.a.x == 1 && l.a.z == 3 && l.b.x == 0 && l.b.z == 6) correct++;
  tests++; if (sizeof(b) == 5 * sizeof(I64) && b[4] == 1 && b[0] == 0) correct++;
  tests++; if (c[0] == 1 && c[2] == 0 && m[1][2] == 9 && m[0][0] == 0) correct++;
  tests++; if (q.a == 0 && q.b == 200 && q.c == 0.0) correct++;
  tests++; if (init_gp.x == 0 && init_gp.z == 3 && init_ga[2] == 5 && init_ga[3] == 0) correct++;
  tests++; if (init_gb[1] == 2 && init_gb[5] == 0) correct++;
  tests++; if (init_gq.a == -1 && init_gq.b == 0 && init_gq.c == 2.5) correct++;
  tests++; if (init_gq2.b == 7 && init_gq2.c == 2.5 && init_gu.d == 1.5) correct++;
  tests++; if (t == 33) correct++;
  tests++; if (InitSumV((InitP){4, 5, 6}) == 15 && InitSumP(&(InitP){1, 2, 3}) == 6) correct++;
  tests++; if (pq->x == 0 && pq->z == 10 && arr[2] == 6) correct++;
  tests++; if (asg.y == 7 && asg.x == 0 && (InitP){.y = 8}.y == 8) correct++;
  tests++; if ((I64){42} == 42 && (F64){1.25} * 2 == 2.5) correct++;

  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

#include "testhelper.HC"

/* A unary operator before a call takes the call's whole postfix chain:
 * `!!Get(c)->w` is `!!(Get(c)->w)`, as Baptize writes utf8proc's
 * `!!utf8proc_get_property(c)->ambiguous_width`. The same after a
 * postfix step: `&p++->w` is `&((p++)->w)`, as in lua's
 * `&L->top.p++->val`. */

class P { I64 w; I64 v[3]; };
P gp;
P *Get(I64 c) { gp.w = c; gp.v[1] = c * 10; return &gp; }

I32 Main()
{
  I64 correct = 0, tests = 0;
  "Test - unary before a call's postfix chain: ";

  tests++; if (!!Get(3)->w == 1 && !!Get(0)->w == 0) correct++;
  tests++; if (-Get(4)->w == -4) correct++;
  tests++; if (!Get(0)->w) correct++;
  tests++; if (~Get(0)->v[1] == -1 && -Get(2)->v[1] == -20) correct++;
  tests++; if (&Get(5)->w == &gp.w) correct++;
  tests++; if (*&Get(6)->v[1] == 60) correct++;

  P arr[3]; arr[0].w = 10; arr[1].w = 20; arr[2].w = 30;
  P *p = arr;
  I64 *q = &p++->w;
  tests++; if (q == &arr[0].w && p == &arr[1]) correct++;
  tests++; if (-p--->w == -20 && p == arr) correct++;

  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

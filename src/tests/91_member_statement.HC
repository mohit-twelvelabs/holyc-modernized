#include "testhelper.HC"

/* A member read alone as a statement does nothing, and compiles. C's
 * `(void)fs->ls->L;` marks a value unused; Baptize writes it as the
 * bare `fs->ls->L;`, as in lua's lcode.c */

class A { I64 x; };
class B { A *a; A in; };

I32 Main()
{
  I64 correct = 0, tests = 0;
  "Test - a member read as a statement: ";
  A a; a.x = 4;
  B b; b.a = &a; b.in.x = 5;
  B *pb = &b;

  pb->a;
  pb->a->x;
  b.a;
  b.in.x;
  pb->in;
  tests++; if (pb->a->x == 4 && b.in.x == 5) correct++;

  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

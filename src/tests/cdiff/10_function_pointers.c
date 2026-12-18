/* Function designators, global function pointers and calls on any
 * callable expression */
static int sq(int x) { return x * x; }
static int neg(int x) { return -x; }
static int seven(void) { return 7; }

int (*g)(int) = sq;
int (*h)(int);
int (*z)() = 0;

struct S { int (*f)(int); } s = { neg };
static struct S *get_s(void) { return &s; }

typedef int (*unop)(int);
static unop pick(int i) { return i ? sq : neg; }

int apply(int (*)(int), int);
int apply(int (*f)(int), int v) { return f(v); }

int main(void)
{
  printf("%d %d\n", g(5), z == 0);
  h = neg;
  printf("%d %d %d\n", h(3), apply(g, 4), apply(&neg, 4));
  printf("%d %d\n", ((int (*)(void))seven)(), (seven)());
  printf("%d %d %d\n", (*g)(3), (*sq)(2), (&sq)(6));
  printf("%d %d %d\n", get_s()->f(8), (*s.f)(9), pick(1)(5) + pick(0)(5));
  g = h;
  printf("%d\n", g(9));
  return 0;
}

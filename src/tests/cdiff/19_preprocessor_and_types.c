/* Macro bodies kept as text, #pragma push_macro / pop_macro, string
 * pasting in an array initialiser, int-typed comparisons, LP64 macros,
 * unsigned enums in bit-fields, and declarators in extern declarations,
 * struct fields, block statics and for initialisers */
#include <stdio.h>
#include <inttypes.h>

#define X 1 + 2
#define M (0u - 1)
#define SH 1 << 3
#define MID "b"
char pasted[] = "a" MID "c";

extern int (*hook)(int);
extern void (*sig(int, void (*)(int)))(int);
typedef int fn_t(int);
fn_t seven;

enum code { LOW = 1, HIGH = 148 };
struct node { enum code code : 8; unsigned flag : 1; };
struct T { int (*rows)[3]; int (*tbl[2])(int); };

int inc(int x) { return x + 1; }
int dbl(int x) { return x * 2; }
int (*hook)(int) = inc;
static void handler(int s) { printf("h%d\n", s); }
void (*sig(int n, void (*h)(int)))(int) { h(n); return h; }
int seven(int x) { return x * 7; }

int main(void)
{
  long a = 1, b = 2;
  int64_t big = 7;
  printf("%d %d %d %s %d\n", X * 3, M > 0, SH + 1, pasted, (int)sizeof pasted);
#define V "one"
#pragma push_macro("V")
#undef V
#define V "two"
  printf("%s ", V);
#pragma pop_macro("V")
  printf("%s %" PRId64 "\n", V, big);
  printf("%d %d %d %d\n", (int)sizeof(a < b), (int)sizeof(!a), (int)sizeof(a && b), a < b);
#ifdef __LP64__
  printf("LP64 %d %d\n", __SIZEOF_LONG__, __SIZEOF_POINTER__);
#endif
  struct node n; n.code = HIGH; n.flag = 1;
  printf("%d %d\n", n.code == HIGH, (int)n.code);
  int grid[2][3] = {{1, 2, 3}, {4, 5, 6}};
  struct T t; t.rows = grid; t.tbl[0] = inc; t.tbl[1] = dbl;
  static int (*sp)[3]; sp = grid;
  int s = 0;
  for (int (*r)[3] = grid; r < grid + 2; r++) s += (*r)[1];
  sig(3, handler)(4);
  printf("%d %d %d %d %d %d\n", hook(1), seven(2), t.rows[1][2], t.tbl[1](5), sp[1][0], s);
  return 0;
}

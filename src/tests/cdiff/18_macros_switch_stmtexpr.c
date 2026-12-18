/* Statement expressions, macro redefinition and a default case in the
 * middle of a switch (fallthrough follows source order) */
#include <stdio.h>
static void set(int *p) { *p = 41; }
static int *get(int *p) { return ({ if (!p) return 0; p; }); }
#define MAX(a,b) ({ int _a = (a), _b = (b); _a > _b ? _a : _b; })
int main(void)
{
  int x = ({ int t; set(&t); t + 1; });
  int y = 5, *py = get(&y);
  int i = 0, m = MAX(i++, 3);
  printf("%d %d %d %d\n", x, *py, m, i);
#define V 1
  int a = V;
#undef V
#define V 2
  int b = V;
#undef V
#define V(x) ((x) * 10)
  int c = V(4);
  printf("%d %d %d\n", a, b, c);
  int s = 0;
  for (int k = 0; k < 6; k++) {
    switch (k) {
      case 0: s += 1;
      case 1: s += 10; break;
      default: { s += 100; } break;
      case 4: ;
      case 5: s += 1000;
    }
  }
  printf("%d\n", s);
  return 0;
}

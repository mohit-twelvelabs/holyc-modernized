/* Idioms real libraries lean on: empty macros, the comma operator,
 * `->` on an array, copying anonymous structs and unions, <float.h>
 * and <locale.h> */
#include <float.h>
#include <locale.h>
#define API
#define CDECL

typedef struct { int x, y; } P;
typedef union { int i; unsigned char b[4]; } U;
typedef struct { void *(CDECL *alloc)(unsigned long); int n; } Hooks;

static P origin;
API static int twice(int v) { return v * 2; }

int main(void)
{
  int a = 0, b = 0, i, k;
  for (i = 0, k = 10; i < 3; (void)a++, b += 2, i++) k--;
  /* Apart: C leaves the order arguments are evaluated in unspecified */
  int c = (a = 7, a + 1);
  printf("%d %d %d %d\n", a, b, k, c);
  P p = { 3, 4 }, q;
  q = p; origin = q;
  U u, w; u.i = 0x01020304; w = u;
  P arr[2]; arr->x = 5; arr->y = twice(arr->x);
  Hooks h[1]; h->n = 3;
  printf("%d %d %d %d %d\n", origin.x + origin.y, w.b[0], arr[0].x, arr[0].y, h[0].n);
  printf("%d %d %d\n", FLT_MANT_DIG, DBL_DIG, DBL_MAX > 1e308);
  struct lconv *lc = localeconv();
  printf("[%s]\n", lc->decimal_point);
  return 0;
}

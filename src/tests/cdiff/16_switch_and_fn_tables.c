/* Case bodies that start with a block or an empty statement, tables
 * of function pointers, static function pointers, `extern` on a
 * definition, and comparing a pointer with a function */
#include <stdlib.h>
#define CHECK_NULL(ptr, ...) if ((ptr) == NULL) { __VA_ARGS__; return NULL; }

static int *pick(int t) {
  int *ret;
  switch (t & 0x1F) {
    case 30: ret = malloc(sizeof *ret); CHECK_NULL(ret); *ret = 1; break;
    case 8: case 9: ret = malloc(sizeof *ret); CHECK_NULL(ret, free(ret)); *ret = 3; break;
    case 4: { ret = malloc(sizeof *ret); } *ret = 4; break;
    default: ; ret = malloc(sizeof *ret); *ret = 5; break;
  }
  return ret;
}

static double neg(double a) { return -a; }
static double dbl(double a) { return a * 2; }
static double sq(double a) { return a * a; }
double (*gtab[3])(double) = { neg, dbl, sq };
extern int answer(void) { return 42; }

int main(void)
{
  printf("%d %d %d %d\n", *pick(30), *pick(9), *pick(4), *pick(2));
  static double (*const tab[2][2])(double) = { {neg, dbl}, {sq, NULL} };
  static int (*ans)(void) = answer;
  const void *f = (const void *)dbl;
  printf("%g %g %g %g\n", tab[0][0](3), tab[0][1](3), tab[1][0](3), gtab[2](5));
  printf("%d %d %d %d\n", ans(), f == dbl, f == neg, tab[1][1] == NULL);
  return 0;
}

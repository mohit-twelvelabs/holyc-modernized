/* The hcc C headers: libc calls, va_list, function decay, extern data */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <limits.h>
#include <ctype.h>
#include <math.h>
#include <assert.h>
#include <errno.h>
#include <stdarg.h>

static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int sum(int n, ...)
{
  va_list ap; int s = 0, i;
  va_start(ap, n);
  for (i = 0; i < n; i++) s += va_arg(ap, int);
  va_end(ap);
  return s;
}

extern int twice(int x);
int twice(int x) { return x * 2; }
static int apply(int (*f)(int), int v) { return f(v); }

int main(void)
{
  int v[5] = {5, 3, 9, 1, 7};
  char buf[32];
  uint32_t u = UINT32_MAX;
  bool ok = true;
  qsort(v, 5, sizeof(int), cmp);
  snprintf(buf, sizeof buf, "%d-%d", v[0], v[4]);
  fprintf(stdout, "%s %u %d %d\n", buf, u, INT_MAX, ok);
  printf("%d %c %.3f %d\n", isdigit('7') != 0, toupper('q'), sqrt(2.0), (int)strlen("hello"));
  printf("%d\n", sum(4, 1, 2, 3, 4));
  errno = 0; strtol("99999999999999999999", NULL, 10); printf("%d\n", errno == ERANGE);
  assert(v[0] == 1);
  printf("%d %d\n", apply(twice, 21), apply(&twice, 4));
  fputs("done\n", stderr);
  return EXIT_SUCCESS;
}

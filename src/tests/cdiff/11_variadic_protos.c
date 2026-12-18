/* Variadic prototypes: called before the body, and libc ones */
#include <stdio.h>
#include <stdarg.h>
int sum(int n, ...);
int vsum(int n, ...);
static int early(void) { return sum(3, 10, 20, 30) + sum(0); }
int sum(int n, ...)
{
  va_list ap; int s = 0, i;
  va_start(ap, n);
  for (i = 0; i < n; i++) s += va_arg(ap, int);
  va_end(ap);
  return s;
}
int vsum(int n, ...) { return n; }
extern int twice(int x);
static int (*early_fp)(int) = &twice;
static int early_twice(void) { return twice(5) + early_fp(1); }
int twice(int x) { return x * 2; }

int main(void)
{
  printf("%d %d %d\n", early(), sum(2, 5, 6), vsum(4));
  printf("%d\n", early_twice());
  fprintf(stdout, "%s %d %5.2f\n", "libc", 42, 2.5);
  return 0;
}

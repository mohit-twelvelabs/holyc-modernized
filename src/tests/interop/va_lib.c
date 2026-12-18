#include <stdarg.h>
#include <stdio.h>
struct s3 { char x[3]; }; struct s12 { char x[12]; }; struct s20 { char x[20]; };
struct h2 { float a, b; }; struct d3 { double a, b, c; };
void show(int n, ...)
{
  va_list ap; va_start(ap, n);
  struct s3 a = va_arg(ap, struct s3);
  int i = va_arg(ap, int);
  struct s12 b = va_arg(ap, struct s12);
  struct s20 c = va_arg(ap, struct s20);
  struct h2 h = va_arg(ap, struct h2);
  double d = va_arg(ap, double);
  struct d3 e = va_arg(ap, struct d3);
  long l = va_arg(ap, long);
  printf("%d %.3s %d %.12s %.20s %.1f %.1f %.2f %.1f %.1f %ld\n", n, a.x, i, b.x, c.x, h.a, h.b, d, e.a, e.c, l);
  va_end(ap);
}

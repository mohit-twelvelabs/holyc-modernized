/* C variadic functions: va_arg of each class, va_copy, vsnprintf
 * wrappers and calls through variadic function pointers */
#include <stdio.h>
#include <stdarg.h>
static char buf[128];
static int logf_(const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  fputs(buf, stdout);
  return n;
}
double avg(int n, ...)
{
  va_list ap; double s = 0; int i;
  va_start(ap, n);
  for (i = 0; i < n; i++) s += va_arg(ap, double);
  va_end(ap);
  return s / n;
}
long mix(int n, ...)
{
  va_list ap, cp; long s = 0;
  va_start(ap, n);
  va_copy(cp, ap);
  s += va_arg(ap, int); s += (long)va_arg(ap, char *)[0]; s += va_arg(ap, long);
  s += va_arg(cp, int);
  va_end(ap); va_end(cp);
  return s;
}
int (*pf)(const char *, ...) = &printf;
int (*lf)(const char *, ...) = logf_;
int main(void)
{
  int n = logf_("%s=%d %5.2f %c|\n", "x", 42, 3.5, 'q');
  printf("%d %.3f %ld\n", n, avg(3, 1.0, 2.0, 4.5), mix(3, 7, "A", 100L));
  pf("%d %s\n", 5, "via-ptr");
  lf("%d %s\n", 6, "via-ptr2");
  return 0;
}

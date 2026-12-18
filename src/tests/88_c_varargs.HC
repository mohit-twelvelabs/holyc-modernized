#include "testhelper.HC"
#include <stdarg.h>
#include <stdio.h>

/* `extern "c" ...` is C's `...`: the extra arguments come the platform
 * C way and <stdarg.h> walks them. HolyC's own `...` (argc/argv) is
 * untouched. */

I32 CSum(I32 n, extern "c" ...)
{
  va_list ap; I32 s = 0, i;
  va_start(ap, n);
  for (i = 0; i < n; i++) s += va_arg(ap, I32);
  va_end(ap);
  return s;
}

F64 CAvg(I32 n, extern "c" ...)
{
  va_list ap; F64 s = 0; I32 i;
  va_start(ap, n);
  for (i = 0; i < n; i++) s += va_arg(ap, F64);
  va_end(ap);
  return s / n;
}

I64 HolySum(...)
{
  I64 s = 0, i;
  for (i = 0; i < argc; i++) s += argv[i];
  return s;
}

I32 (*fmt_fn)(U8 *, U64, U8 *, extern "c" ...) = &snprintf;
I32 (*sum_fn)(I32, extern "c" ...) = &CSum;

class Fmt
{
  I32 (*fmt)(U8 *buf, U64 len, U8 *f, extern "c" ...);
};

I32 Main()
{
  "Test - extern \"c\" ... (C variadics in HolyC): ";
  U8 buf[64];
  Fmt f;
  I32 (*loc)(U8 *, U64, U8 *, extern "c" ...) = &snprintf;
  I64 correct = 0;

  if (CSum(3, 10, 20, 30) == 60) correct++;
  if (CAvg(2, 1.0, 2.0) == 1.5) correct++;
  if (sum_fn(2, 4, 5) == 9) correct++;
  fmt_fn(buf, 64, "%d %s %ld", 1, "two", 3);
  if (!StrCmp(buf, "1 two 3")) correct++;
  f.fmt = &snprintf;
  f.fmt(buf, 64, "%d-%d", 4, 5);
  if (!StrCmp(buf, "4-5")) correct++;
  loc(buf, 64, "%c%c %.1f", 'h', 'i', 2.5);
  if (!StrCmp(buf, "hi 2.5")) correct++;
  if (HolySum(1, 2, 3, 4) == 10) correct++;

  PrintResult(correct, 7);
  return 0;
}

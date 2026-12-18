#include <stdarg.h>
#include <stdio.h>
#include "cinc/clib.h"
struct pt origin = { 3, 4 };
int logit(const char *fmt, ...) { va_list ap; va_start(ap, fmt); int n = vprintf(fmt, ap); va_end(ap); return n; }
int sum_rows(int (*m)[3], int n) { int s = 0; for (int i = 0; i < n; i++) s += m[i][0] + m[i][2]; return s; }
static int add(int a, int b) { return a + b; }
static int mul(int a, int b) { return a * b; }
int (*get_op(int which))(int, int) { return which ? mul : add; }

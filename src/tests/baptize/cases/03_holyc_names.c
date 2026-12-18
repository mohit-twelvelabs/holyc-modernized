/* C names that HolyC uses for itself: types, keywords and tos.HH names */
#include <stdio.h>

typedef struct U8 { int v; } U8;
struct I64 { int w; };
int argc_count(int argc) { return argc + 1; }
int Fs = 3;
int class = 4;
int lock = 5;
int reg = 6;
int noreg = 7;
int public = 8;
int Print(int x) { return x * 2; }
int StrLen(const char *s) { int n = 0; while (*s++) n++; return n; }

int main(void)
{
  U8 u = { 1 };
  struct I64 w = { 2 };
  int argv = 9;
  printf("%d %d %d %d %d\n", u.v, w.w, argc_count(1), Fs, class);
  printf("%d %d %d %d %d %d\n", lock, reg, noreg, public, Print(4), argv);
  printf("%d\n", StrLen("holy"));
  return 0;
}

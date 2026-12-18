#include <stdio.h>
struct s3 { char x[3]; }; struct s12 { char x[12]; }; struct s20 { char x[20]; };
struct h2 { float a, b; }; struct d3 { double a, b, c; };
void show(int n, ...);
int main(void)
{
  struct s3 a = {"abc"}; struct s12 b = {"0123456789AB"}; struct s20 c = {"ABCDEFGHIJKLMNOPQRST"};
  struct h2 h = {1.5f, 2.5f}; struct d3 e = {7.5, 8.5, 9.5};
  show(1, a, 42, b, c, h, 3.25, e, 99L);
  return 0;
}

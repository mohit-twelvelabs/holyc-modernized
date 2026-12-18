// HolyC using a C header written with C's rules: a C variadic, #undef and
// #define, a macro body of several tokens, a pointer-to-array parameter
// and a function returning a function pointer

#include <clib.h>
U0 Main()
{
  I32 grid[2][3];
  grid[0][0] = 1; grid[0][2] = 3; grid[1][0] = 4; grid[1][2] = 6;
  logit("hello %d %s %.2f\n", 42, "temple", 2.5);
  "V=%d SUM*3=%d origin=%d,%d rows=%d\n", V, SUM * 3, origin.x, origin.y, sum_rows(grid, 2);
  "op=%d\n", get_op(1)(6, 7);
}

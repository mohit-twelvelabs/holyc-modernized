/* C declarators: pointers to arrays, functions returning function
 * pointers, function typedefs, abstract and qualified parameters, and
 * struct tags that share a name with a variable */
#include <stdio.h>

typedef int fn_t(int);
typedef int (*binop)(int, int);

int inc(int x) { return x + 1; }
int add(int a, int b) { return a + b; }
int mul(int a, int b) { return a * b; }

int (*pick(int w))(int, int) { return w ? mul : add; }
int f(int a), g(int a), shared;
int f(int a) { return a * 10; }
int g(int a) { return a * 100; }

int grid[2][3] = {{1, 2, 3}, {4, 5, 6}};
int (*row)[3] = grid;
binop table[2] = { add, mul };

int sum_rows(int (*m)[3], int n)
{
  int s = 0;
  for (int i = 0; i < n; i++) s += m[i][0] + m[i][2];
  return s;
}
int first(int v[static 3]) { return v[0]; }
int apply(int (int), int);
int apply(int op(int), int v) { return op(v); }
int unproto();
int unproto(int a, int b) { return a - b; }

struct tag { int x; } tag = { 77 };

int main(void)
{
  fn_t *p = inc;
  int arr[2][4] = {{0}}, (*q)[4] = arr;
  int local_proto(int);
  int volatile v = 3;
  int * volatile pv = &v;
  q[1][3] = 9;
  q++;
  printf("%d %d %d\n", p(7), (*q)[3], (int)sizeof(*q));
  printf("%d %d %d\n", pick(0)(3, 4), pick(1)(3, 4), table[1](5, 6));
  printf("%d %d %d\n", f(1) + g(1), row[1][1], sum_rows(grid, 2));
  printf("%d %d %d\n", first(grid[1]), apply(inc, 41), unproto(9, 4));
  printf("%d %d %d\n", tag.x, local_proto(5), *pv);
  printf("%d %d\n", (int)sizeof(int (*)[3]), (int)sizeof(int (*)(int)));
  return 0;
}
int local_proto(int x) { return x * 3; }

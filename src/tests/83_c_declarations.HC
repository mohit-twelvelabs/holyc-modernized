#include "testhelper.HC"

/* C declarations: typedef, struct/union/enum tags, the C type names,
 * qualifiers, prefix casts, literal suffixes and _Static_assert. */

typedef long long i64_t;
typedef unsigned char byte;
typedef struct Point { int x; int y; } Point;
typedef struct Node Node;
struct Node { int val; struct Node *next; };
typedef int (*BinOp)(int, int);
typedef enum { RED, GREEN = 5, BLUE } Color;
enum Shape { CIRCLE = 1 << 2, SQUARE };
typedef union { float f; unsigned int bits; } FloatBits;
struct Outer { struct { int a; int b; } inner; union { long l; double d; } u; };
static const unsigned int MAGIC = 42u;
typedef unsigned long size_type, *size_ptr;

_Static_assert(sizeof(int) == 4, "int is 4 bytes");

int c_add(int a, int b) { return a + b; }
int c_mul(int a, int b) { return a * b; }
int apply(BinOp op, int a, int b) { return op(a, b); }

double avg(const double *restrict xs, unsigned long n)
{
  double s = 0;
  for (unsigned long i = 0; i < n; i++) s += xs[i];
  return s / (double)n;
}

static inline int twice(register int x) { return x * 2; }

I32 Main()
{
  I64 correct = 0, tests = 0;
  Point p = {3, 4};
  struct Point q;
  Node a, b;
  i64_t big = 1;
  byte c = 255;
  Color col = BLUE;
  BinOp f = &c_mul;
  double xs[3] = {1.0, 2.0, 6.0};
  struct Outer o;
  size_type st = 7;
  size_ptr sp = &st;
  unsigned short us = 65535;
  signed char sc = -1;
  long double ld = 2.5;
  "Test - C declarations: ";

  q.x = 10; q.y = 20;
  a.val = 1; b.val = 2; a.next = &b; b.next = NULL;
  big = big << 40;
  o.inner.a = 1; o.inner.b = 2; o.u.l = 9;

  tests++; if (p.x + p.y == 7 && q.x + q.y == 30) correct++;
  tests++; if (a.next->val == 2 && sizeof(struct Point) == 8) correct++;
  tests++; if (big == 1099511627776 && c == 255) correct++;
  tests++; if (col == 6 && RED == 0 && GREEN == 5 && SQUARE == 5) correct++;
  tests++; if (MAGIC == 42 && sizeof(MAGIC) == 4) correct++;
  tests++; if (apply(&c_add, 2, 3) == 5 && apply(f, 4, 5) == 20) correct++;
  tests++; if ((int)(char)300 == 44 && (unsigned char)-1 == 255) correct++;
  tests++; if (avg(xs, 3) == 3.0) correct++;
  tests++; if (sizeof(long long) == 8 && sizeof(short) == 2 && sizeof(char) == 1) correct++;
  tests++; if (sizeof(float) == 4 && sizeof(double) == 8 && sizeof(void *) == 8) correct++;
  tests++; if (sizeof(FloatBits) == 4 && sizeof(struct Outer) == 16) correct++;
  tests++; if (o.inner.a + o.inner.b == 3 && o.u.l == 9) correct++;
  tests++; if (*sp == 7 && twice(21) == 42) correct++;
  tests++; if (us == 65535 && sc == -1 && ld == 2.5) correct++;
  tests++; if (0x1Fu == 31 && 10UL == 10 && 1.5f == 1.5 && 1e-2 == 0.01) correct++;
  tests++; if (0755 == 493 && 0b1010 == 10 && 08 == 8) correct++;
  tests++; if (sizeof(int (*)(int)) == 8 && sizeof(int[4]) == 16) correct++;

  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

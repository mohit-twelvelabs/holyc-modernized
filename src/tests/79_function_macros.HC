#include "testhelper.HC"

/* The C preprocessor: function-like and variadic macros, # and ##,
 * token-list object macros and nested conditionals. */

/* Only a `(` touching the name makes a macro function-like */
#define SPACED (1 + 2)
#define TABBED	(3)

#define SQUARE(x) ((x) * (x))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define STR(x) #x
#define XSTR(x) STR(x)
#define CAT(a, b) a##b
#define VERSION 3
#define TYPE I64
#define FIELD(t, n) t n;
#define FMT(buf, fmt, ...) StrPrint(buf, fmt, ##__VA_ARGS__)
#define NAMED(buf, fmt, args...) StrPrint(buf, fmt, args)
#define COUNT_ONE(x) + 1
#define COUNT(L) (0 L(COUNT_ONE))
#define FRUITS(X) X(apple) X(pear) X(fig)
#define EMPTY()
#define ZERO() 0
#define MULTI_LINE(a, b) \
  ((a) +              \
   (b))

class Pair
{
  FIELD(I64, a)
  FIELD(F64, b)
};

#if 0
  #if 1
    #error nested conditionals inside #if 0 must stay dead
  #endif
#elif defined(SQUARE) && VERSION >= 3 && SQUARE(2) == 4
  #define BRANCH 2
#else
  #define BRANCH 3
#endif

#ifdef NEVER_DEFINED
#define SKIPPED(x) x
#elifndef ALSO_NEVER
#define ELIFNDEF_OK 1
#endif

I32 Main()
{
  I64 correct = 0, tests = 0;
  U8 buf[64];
  TYPE CAT(my, Var) = SQUARE(1 + 2);
  Pair p;
  "Test - C preprocessor: ";

  tests++; if (SPACED == 3) correct++;
  tests++; if (TABBED == 3) correct++;
  tests++; if (myVar == 9) correct++;
  tests++; if (MAX(4, 9) == 9 && MAX(9, 4) == 9) correct++;
  tests++; if (!StrCmp(STR(hello world), "hello world")) correct++;
  tests++; if (!StrCmp(XSTR(VERSION), "3")) correct++;
  tests++; if (!StrCmp(STR("q"), "\"q\"")) correct++;
  FMT(buf, "plain");
  tests++; if (!StrCmp(buf, "plain")) correct++;
  FMT(buf, "%d-%s", 5, "x");
  tests++; if (!StrCmp(buf, "5-x")) correct++;
  NAMED(buf, "%d%d", 1, 2);
  tests++; if (!StrCmp(buf, "12")) correct++;
  p.a = 7; p.b = 2.5;
  tests++; if (p.a == 7 && p.b == 2.5) correct++;
  tests++; if (COUNT(FRUITS) == 3) correct++;
  tests++; if (BRANCH == 2) correct++;
  tests++; if (ELIFNDEF_OK == 1) correct++;
  tests++; if (MULTI_LINE(2, 3) == 5) correct++;
  tests++; if (ZERO() EMPTY() == 0) correct++;
  tests++; if (__LINE__ == 79) correct++;

  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

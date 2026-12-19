#include "testhelper.HC"

/* TempleOS `#exe { ... }`: the block runs at compile time and what it
 * StreamPrint()s is compiled in its place. A block in a branch `#if`
 * leaves out never runs (this one would stream text that cannot
 * compile), and a block can itself stream an `#exe`. */

#exe {
  I64 i;
  StreamPrint("I64 squares[6] = {");
  for (i = 0; i < 6; i++) StreamPrint("%d%s", i * i, i < 5 ? "," : "");
  StreamPrint("};\n");
  StreamPrint("I64 Cube(I64 n) { return n * n * n; }\n");
  StreamPrint("U8 *braces = \"{ } in a string\";\n");
}

#if 0
#exe { StreamPrint("this is not HolyC"); }
#endif

#exe { StreamPrint("#exe { StreamPrint(\"I64 nested = 42;\"); }\n"); }

I32 Main()
{
  I64 correct = 0, tests = 0;
  "Test - #exe blocks: ";
  tests++; if (squares[0] == 0 && squares[5] == 25) correct++;
  tests++; if (Cube(3) == 27) correct++;
  tests++; if (!StrCmp(braces, "{ } in a string")) correct++;
  tests++; if (nested == 42) correct++;
  PrintResult(correct, tests);
  return 0;
}

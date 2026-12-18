#include "testhelper.HC"

/* A C entry point: `int main(int argc, char **argv)`. File-scope
 * initialisers run first, `argc`/`argv` are also readable as the
 * globals HolyC has always declared, and main's value is the exit
 * code. */

I64 CMainSeven() { return 7; }
I64 cmain_g = CMainSeven();
I64 cmain_file_argc = argc;

int main(int argc, char **argv)
{
  I64 correct = 0, tests = 0;
  "====\n";
  "C main\n";

  tests++; if (cmain_g == 7) correct++;
  tests++; if (argc >= 1 && argv && argv[0] && StrLen(argv[0]) > 0) correct++;
  tests++; if (cmain_file_argc == argc) correct++;
  tests++; if (argv[argc] == NULL) correct++;

  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

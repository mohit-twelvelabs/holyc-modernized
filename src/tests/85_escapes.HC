#include "testhelper.HC"

/* C escape sequences in strings and char constants: \a \e \? octal
 * (\0 .. \377) and \x with one or two hex digits. Strings are sized by
 * the bytes they decode to, so `U8 b[] = "\033[0m"` is 5 bytes. */

U8 esc_g[2][6] = {"a\tb", "\033x"};
U8 esc_gs[] = "\x41\102C";

I32 Main()
{
  I64 correct = 0, tests = 0;
  "====\n";
  "Escapes\n";

  U8 *s = "\a\e\033[\x7\?\v\101";
  U8 l[2][6] = {"a\tb", "\033x"};
  U8 b[] = "\033[1mbold\033[0m";

  tests++; if (s[0] == 7 && s[1] == 27 && s[2] == 27 && s[3] == '[') correct++;
  tests++; if (s[4] == 7 && s[5] == '?' && s[6] == 11 && s[7] == 'A' && s[8] == 0) correct++;
  tests++; if ('\033' == 27 && '\e' == 27 && '\x7f' == 127 && '\101' == 65) correct++;
  tests++; if ('\a' == 7 && '\b' == 8 && '\\' == 92 && '\0' == 0 && '\377' == 255) correct++;
  tests++; if (sizeof("ab\x41") == 4 && sizeof("\0") == 2 && sizeof("\1234") == 3) correct++;
  tests++; if (sizeof(b) == 13 && b[0] == 27 && b[12] == 0 && StrLen(b) == 12) correct++;
  tests++; if (l[0][1] == 9 && l[1][0] == 27 && l[1][1] == 'x' && l[1][2] == 0) correct++;
  tests++; if (esc_g[0][1] == 9 && esc_g[1][0] == 27 && esc_g[1][1] == 'x') correct++;
  tests++; if (sizeof(esc_gs) == 4 && esc_gs[0] == 'A' && esc_gs[1] == 'B' && esc_gs[3] == 0) correct++;

  PrintResult(correct, tests);
  "====\n";
  return correct != tests;
}

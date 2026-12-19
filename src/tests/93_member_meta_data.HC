#include "testhelper.HC"

/* TempleOS member meta data: `<name> <constant>` pairs after a class
 * field, as in `I64 x format "%d";`. They parse and change nothing.
 *
 * Before, `format` failed the field, and error recovery rewound to the
 * same tokens and failed again, forever: the compiler grew past 40GB
 * in seconds. Now each recovery steps forward, and 50 errors stop the
 * parse. The bad class below is compiled under a watchdog that kills
 * the compiler past 1GB, so a regression fails this test instead of
 * the machine. */

class Meta
{
  I64 x format "X=%d\n", y dft_val 3+4;
  U8 *s fmt "$$FG,RED$$%s" data 1;
  F64 f;
};

I32 Main()
{
  I64 correct = 0, tests = 0;
  "Test - member meta data: ";
  Meta m;
  m.x = 1; m.y = 2; m.s = "s"; m.f = 1.5;
  tests++; if (m.x == 1 && m.y == 2 && *m.s == 's' && m.f == 1.5) correct++;
  tests++; if (sizeof(Meta) == 32) correct++;

  System("printf 'class P { I64 x 5; };\\n' > /tmp/hcc-93-bad.HC");
  /* exit 3 = still running after 20s or over 1GB */
  I64 rc = System(
    "../../hcc $HCC_TEST_FLAGS -jit /tmp/hcc-93-bad.HC >/dev/null 2>&1 & p=$!; "
    "i=0; while [ $i -lt 200 ]; do "
    "  r=$(ps -o rss= -p $p 2>/dev/null); [ -z \"$r\" ] && break; "
    "  [ \"$r\" -gt 1048576 ] && { kill -9 $p; exit 3; }; "
    "  sleep 0.1; i=$((i+1)); done; "
    "kill -0 $p 2>/dev/null && { kill -9 $p; exit 3; }; "
    "wait $p; [ $? -ne 0 ]");
  tests++; if (rc == 0) correct++;
  System("rm -f /tmp/hcc-93-bad.HC");

  PrintResult(correct, tests);
  return 0;
}

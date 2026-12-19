#include "testhelper.HC"

/* TempleOS `lock { ... }`: every lock block shares one lock. Four
 * threads add 100000 each under it and lose nothing (without it they
 * lose about two thirds); `return` and `break` out of a lock give it
 * back, or the last thread would wait forever; a lock block inside
 * another of the same thread goes on. The threaded program runs as its
 * own process under a watchdog, so a lock never given back fails this
 * test instead of hanging the suite. A lock block also works at top
 * level, outside any function. */

U8 *prog = "I64 counter = 0, plain = 0;\n\nU0 Worker(U0 *arg)\n{\n  I64 i;\n  for (i = 0; i < 100000; i++) {\n    lock { counter++; }\n  }\n}\n\nI64 EarlyReturn(I64 v) { lock { if (v > 0) return v * 2; } return -1; }\n\nU0 Main()\n{\n  pthread_t *th[4];\n  I64 i;\n  for (i = 0; i < 4; i++) pthread_create(&th[i], NULL, &Worker, NULL);\n  for (i = 0; i < 4; i++) pthread_join(th[i], NULL);\n  \"%d\\n\", counter;\n  \"%d\\n\", EarlyReturn(21);\n  for (i = 0; i < 3; i++) { lock { if (i == 1) break; plain++; } }\n  lock { lock { plain += 10; } }\n  \"%d\\n\", plain;\n  pthread_create(&th[0], NULL, &Worker, NULL);\n  pthread_join(th[0], NULL);\n  \"%d\\n\", counter;\n}\nMain;\nlock { lock { counter++; } }\n\"%d\\n\", counter;\n";

I32 Main()
{
  I64 correct = 0, tests = 0;
  "Test - lock blocks: ";
  FileWrite("/tmp/hcc-97-lock.HC", prog, StrLen(prog));
  U8 *watch =
    "  p=$!; i=0; while [ $i -lt 300 ]; do "
    "  kill -0 $p 2>/dev/null || break; sleep 0.1; i=$((i+1)); done; "
    "kill -0 $p 2>/dev/null && { kill -9 $p; exit 3; }; wait $p";
  U8 *cmd = StrPrint(NULL,
    "../../hcc $HCC_TEST_FLAGS -jit /tmp/hcc-97-lock.HC > /tmp/hcc-97-jit.txt & %s", watch);
  tests++; if (System(cmd) == 0) correct++;
  cmd = StrPrint(NULL,
    "../../hcc $HCC_TEST_FLAGS /tmp/hcc-97-lock.HC -o /tmp/hcc-97-lock && "
    "/tmp/hcc-97-lock > /tmp/hcc-97-aot.txt & %s", watch);
  tests++; if (System(cmd) == 0) correct++;
  tests++; if (System("printf '400000\\n42\\n11\\n500000\\n500001\\n' | "
                      "cmp -s - /tmp/hcc-97-jit.txt") == 0) correct++;
  tests++; if (System("cmp -s /tmp/hcc-97-jit.txt /tmp/hcc-97-aot.txt") == 0) correct++;
  System("rm -f /tmp/hcc-97-lock.HC /tmp/hcc-97-lock /tmp/hcc-97-jit.txt /tmp/hcc-97-aot.txt");
  PrintResult(correct, tests);
  return 0;
}

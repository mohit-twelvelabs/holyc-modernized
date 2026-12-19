// Baptized from collatz.c by `hcc -baptize`
#include <stdio.h>

class stats
{
  U64 steps;
  U64 peak;
};

static stats collatz(U64 n);
I32 main();

static stats collatz(U64 n)
{
  stats s = {.steps = 0, .peak = n};
  while (n != 1)
  {
    n = (n % 2) ? ((3 * n) + 1) : (n / 2);
    if (n > s.peak)
    {
      s.peak = n;
    }
    s.steps++;
  }
  return s;
}

I32 main()
{
  for (U64 n = 25; n <= 30; n++)
  {
    stats s = collatz(n);
    printf("%lu: %lu steps, peak %lu\n", n, s.steps, s.peak);
  }
  return 0;
}


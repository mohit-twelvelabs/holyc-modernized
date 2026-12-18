/* A labelled statement as the body of a loop or an if: the label and
 * the statement after it are the body, together */
#include <stdio.h>

int main(void)
{
  int i = 3, n = 0, back = 0;
  while (i--)
    again: n++;
  printf("%d\n", n);
  if (back) { printf("back %d %d\n", n, i); return 0; }

  i = 2; n = 0;
  goto in;
  while (i--)
    in: n += 10;
  printf("%d %d\n", n, i);

  n = 0;
  for (i = 0; i < 4; i++)
    if (i & 1)
      odd: n += i;
    else
      even: n -= 1;
  printf("%d\n", n);

  i = 0;
  do
    top: i++;
  while (i < 5);
  printf("%d\n", i);
  if (!back) { back = 1; i = 0; goto again; }  /* runs `n++` once more */
  return 0;
}

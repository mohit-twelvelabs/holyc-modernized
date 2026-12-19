// HolyC calling C. A real C header is read with C's rules, and its
// functions are called like any HolyC function.
#include <string.h>
#include <stdlib.h>

I32 Cmp(U0 *a, U0 *b)
{
  return *a(I64 *) - *b(I64 *);
}

U0 Main()
{
  U8 *verse = "Let there be light";
  "strlen says %d\n", strlen(verse);

  I64 nums[6] = {42, 7, 19, 3, 88, 1};
  qsort(nums, 6, sizeof(I64), &Cmp);
  for (I64 i = 0; i < 6; i++) "%d ", nums[i];
  "\n";
}

Main;

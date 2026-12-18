#include "psalter.h"

I32 Main(I32 argc, U8 **argv)
{
  Psalm *p = psalter_find(23);
  "%d: %s\n", p->number, p->first_line;
  for (I64 i = 1; i < argc; i++) "arg %s\n", argv[i];
  return psalter_count() + argc;
}

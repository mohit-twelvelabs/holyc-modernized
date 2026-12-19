#include "psalter.h"

/* As in TempleOS, the program is the code at the top level */
Psalm *p = psalter_find(23);
"%d: %s\n", p->number, p->first_line;
for (I64 i = 1; i < argc; i++) "arg %s\n", argv[i];
Exit(psalter_count() + argc);

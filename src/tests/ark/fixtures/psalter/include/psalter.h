#ifndef PSALTER_H
#define PSALTER_H
#include <stddef.h>
typedef struct { int number; const char *first_line; } Psalm;
const Psalm *psalter_find(int number);
size_t psalter_count(void);
unsigned long psalter_hash(const char *s);
#endif

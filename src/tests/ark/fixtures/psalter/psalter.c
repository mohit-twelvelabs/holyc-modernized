#include <string.h>
#include "psalter.h"

static const Psalm psalms[] = {
    {1, "Blessed is the man"},
    {23, "The LORD is my shepherd"},
    {100, "Make a joyful noise"},
#if defined(PSALTER_PRAISE) && defined(PSALTER_LOUD)
    {150, "Praise ye the LORD"},
#endif
};

const Psalm *psalter_find(int number) {
    for (size_t i = 0; i < sizeof psalms / sizeof psalms[0]; i++)
        if (psalms[i].number == number) return &psalms[i];
    return NULL;
}

size_t psalter_count(void) { return sizeof psalms / sizeof psalms[0]; }

unsigned long psalter_hash(const char *s) {
    unsigned long h = 5381;
    while (*s) h = h * 33 ^ (unsigned char)*s++;
    return h;
}

#include <stdio.h>
#include "psalter.h"

int main(void) {
    for (int n = 0; n <= 150; n++) {
        const Psalm *p = psalter_find(n);
        if (p) printf("%d: %s %lu\n", p->number, p->first_line,
                      psalter_hash(p->first_line));
    }
    printf("%zu psalms\n", psalter_count());
    return (int)psalter_count();
}

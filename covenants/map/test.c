/* Sets, gets, overwrites, removes and walks rxi's map */
#include <stdio.h>
#include <string.h>
#include "map.h"

int main(void) {
    map_int_t m;
    map_init(&m);
    char key[32];
    for (int i = 0; i < 1000; i++) {
        snprintf(key, sizeof key, "key%d", i);
        map_set(&m, key, i * 3);
    }
    map_set(&m, "key7", -7);
    for (int i = 0; i < 1000; i += 2) {
        snprintf(key, sizeof key, "key%d", i);
        map_remove(&m, key);
    }
    int *v = map_get(&m, "key7");
    int *gone = map_get(&m, "key8");
    printf("key7 %d, key8 %s, key999 %d\n", v ? *v : 0, gone ? "found" : "gone",
           *map_get(&m, "key999"));
    long sum = 0; int n = 0;
    const char *k;
    map_iter_t it = map_iter(&m);
    while ((k = map_next(&m, &it))) { sum += *map_get(&m, k); n++; }
    printf("%d entries, sum %ld\n", n, sum);
    map_str_t s;
    map_init(&s);
    map_set(&s, "in", "the beginning");
    map_set(&s, "was", "the word");
    printf("%s / %s\n", *map_get(&s, "in"), *map_get(&s, "was"));
    map_deinit(&s);
    map_deinit(&m);
    return 0;
}

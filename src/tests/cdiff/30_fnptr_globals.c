/* File-scope function pointers set to a function's address: written as
 * data, not code run from the entry point (parson's
 * `static JSON_Malloc_Function parson_malloc = malloc;`), and a typedef'd
 * return type before `(*name)` read as a declarator, not a call. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void *(*alloc_fn)(size_t);
typedef unsigned long word;

static int twice(int x) { return 2 * x; }
static word thrice(word x) { return 3 * x; }

static alloc_fn my_alloc = malloc;
static void (*my_free)(void *) = free;
int (*g)(int) = &twice;
static size_t (*len)(const char *) = (size_t (*)(const char *))strlen;
size_t (*len2)(const char *) = strlen;
word (*w)(word) = thrice;
word (*unset)(word);
static const char *none = (const char *)0;
static void *sixteen = (void *)16;
static const unsigned char *sigma = (const unsigned char *)"expand 32-byte k";

int main(void) {
    char *p = my_alloc(8);
    strcpy(p, "amen");
    printf("%s %d %zu %zu %lu %d\n", p, g(21), len(p), len2("selah"),
           w(5), unset == NULL);
    printf("%d %ld %c%c\n", none == NULL, (long)sixteen, sigma[0], sigma[15]);
    my_free(p);
    return 0;
}

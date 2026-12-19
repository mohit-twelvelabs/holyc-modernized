#ifndef HEADER_TYPES_H
#define HEADER_TYPES_H
#include <stddef.h>
/* A header's types stay the header's, even held by value in the C
 * file's own: lua's ldo.c holds lzio.h's Mbuffer and lparser.h's
 * Dyndata, which has an unnamed struct member */
typedef struct Buf { char *b; size_t n; } Buf;
typedef struct Dyn {
    struct { int *arr; int n; } actvar;
    int gt;
} Dyn;
typedef struct { int w; } Plain;
/* a header field named like a type keeps its name: the header is C */
struct node { int v; };
typedef struct Holder { struct node *node; } Holder;
#endif

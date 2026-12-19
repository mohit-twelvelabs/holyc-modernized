/* Found by building sds and vec under Ark:
 *  - __attribute__((packed)) lays a struct out with no padding (sds's
 *    string headers), before the tag, after `}`, on a typedef or union
 *  - a flexible array member takes no room, but the padding before it
 *    stays (sizeof(struct { short; short; char; char buf[]; }) == 6)
 *  - __LINE__ in a macro call spread over lines is a line of the call
 *    (C leaves which unspecified: clang and hcc give the `)`'s, gcc the
 *    name's), not one past it
 *  - #include "limits.h" not beside the file means <limits.h> */
#include "limits.h"
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>

struct __attribute__ ((__packed__)) hdr16 { uint16_t len; uint16_t alloc; unsigned char flags; char buf[]; };
struct __attribute__ ((__packed__)) hdr64 { uint64_t len; uint64_t alloc; unsigned char flags; char buf[]; };
struct loose { uint16_t len; uint16_t alloc; unsigned char flags; char buf[]; };
typedef struct { uint8_t a; uint32_t b; } __attribute__((packed)) T1;
struct T2 { uint8_t a; uint64_t b; uint16_t c; } __attribute__((__packed__));
union __attribute__((packed)) U1 { char c; int i; };

#define WHERE(cond) printf("line %d: %d\n", __LINE__ >= 35 && __LINE__ <= 36 ? 35 : __LINE__, (cond))

int main(void) {
    printf("%zu %zu %zu\n", sizeof(struct hdr16), sizeof(struct hdr64), sizeof(struct loose));
    printf("%zu %zu off=%zu %zu\n", sizeof(T1), sizeof(struct T2),
           offsetof(struct T2, c), sizeof(union U1));
    unsigned char raw[64] = {0};
    struct hdr64 *h = (struct hdr64 *)raw;
    h->len = 3;
    h->flags = 7;
    printf("flags at %d: %d\n", (int)((unsigned char *)&h->flags - raw), raw[16]);
    T1 t; t.a = 1; t.b = 0xdeadbeef;
    printf("%x\n", t.b);
    WHERE(1 +
          1 == 2);
    WHERE(INT_MAX > 0);
    return 0;
}

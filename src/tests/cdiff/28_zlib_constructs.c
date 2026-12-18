/* C that zlib needed: a postfix operator after a parenthesised operand
 * of a prefix one (`*(*pp)++`, `!(p)->ok`), any expression statement
 * as an if body (`if (p) (*fn)(p);`), hex literals holding `f32`/`f64`
 * digits, and <fcntl.h> */
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
typedef struct { unsigned char op, bits; unsigned short val; } code;
struct S { int ok; int v[3]; };
static void release(void *p) { printf("freed %d\n", p != NULL); }
int main(void) {
    code t[4] = {{0}}, *p = t, **table = &p, here = {1, 2, 3};
    *(*table)++ = here;
    *(*table)++ = here;
    *p++ = here;
    printf("%d %d %d %ld\n", t[0].op, t[1].bits, t[2].val, (long)(p - t));
    int a[3] = {5, 6, 7}, *q = a, **qq = &q;
    int x = *(*qq)++;
    printf("%d %d\n", x, *q);
    struct S s = {0, {1, 2, 3}}, *sp = &s;
    printf("%d %d %d\n", !(sp)->ok, -(s).v[1], (sp)->v[2]);
    void (*fn)(void *) = release;
    if (sp) (*fn)(sp);
    if (!sp) (*fn)(NULL); else (*fn)(sp);
    unsigned long long w = 0x9f64e2a1f32ULL;
    printf("%llx\n", w);
    int fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
    printf("%d %d\n", fd >= 0, (O_CREAT & O_TRUNC) == 0);
    if (fd >= 0) close(fd);
    return 0;
}

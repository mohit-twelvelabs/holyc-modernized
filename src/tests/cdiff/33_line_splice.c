/* A backslash-newline in ordinary code splices the lines, as it does in
 * a macro (http-parser's url test table), and lines still count. */
#include <stdio.h>

struct url { int set; int port; };
static struct url urls[] = {
    {.set = (1 << 0) | (1 << 1) |\
            (1 << 3), .port = 80},
    {.set = 1, .port =\
     443},
};

int main(void) {
    int total = urls[0].set +\
                urls[1].port;
    printf("%d %d %d %d\n", urls[0].set, urls[1].port, total, __LINE__);
    return 0;
}

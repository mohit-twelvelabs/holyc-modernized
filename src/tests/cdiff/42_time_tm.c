/* <time.h>'s struct tm and calendar functions, and <stdio.h>'s tmpnam:
 * Lua's os and io libraries. */
#include <stdio.h>
#include <stddef.h>
#include <time.h>
int main(void) {
    time_t t = 1000000000;
    struct tm *g = gmtime(&t);
    char buf[64];
    size_t n = strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S %a %j", g);
    struct tm copy = *g;
    copy.tm_isdst = 0;
    printf("%zu %s %d %d %zu %zu\n", n, buf, g->tm_yday, g->tm_wday,
           sizeof(struct tm), offsetof(struct tm, tm_zone));
    struct tm r; gmtime_r(&t, &r);
    printf("%d %d %s", r.tm_year, r.tm_mon, asctime(&r));
    printf("%d\n", L_tmpnam >= 20);
    return 0;
}

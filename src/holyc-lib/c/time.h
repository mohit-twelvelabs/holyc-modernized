#ifndef __HCC_TIME_H
#define __HCC_TIME_H
#include <stddef.h>

#ifndef __HCC_TIME_T
#define __HCC_TIME_T
typedef long time_t;
#endif
typedef unsigned long clock_t;
#ifdef __APPLE__
#define CLOCKS_PER_SEC 1000000
#else
#define CLOCKS_PER_SEC 1000000
#endif

/* The same in Apple's libc and glibc */
struct tm {
    int tm_sec;
    int tm_min;
    int tm_hour;
    int tm_mday;
    int tm_mon;
    int tm_year;
    int tm_wday;
    int tm_yday;
    int tm_isdst;
    long tm_gmtoff;
    char *tm_zone;
};

time_t time(time_t *t);
clock_t clock(void);
double difftime(time_t a, time_t b);
time_t mktime(struct tm *tm);
struct tm *gmtime(const time_t *t);
struct tm *localtime(const time_t *t);
struct tm *gmtime_r(const time_t *t, struct tm *out);
struct tm *localtime_r(const time_t *t, struct tm *out);
size_t strftime(char *s, size_t max, const char *format, const struct tm *tm);
char *asctime(const struct tm *tm);
char *ctime(const time_t *t);

#endif

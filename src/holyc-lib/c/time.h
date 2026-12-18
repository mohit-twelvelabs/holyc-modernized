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

time_t time(time_t *t);
clock_t clock(void);
double difftime(time_t a, time_t b);

#endif

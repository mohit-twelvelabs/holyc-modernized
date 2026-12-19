#ifndef __HCC_SYS_TYPES_H
#define __HCC_SYS_TYPES_H
#include <stddef.h>

typedef long ssize_t;
typedef long long off_t;
typedef int pid_t;
typedef unsigned int uid_t;
typedef unsigned int gid_t;
typedef unsigned int id_t;
#ifndef __HCC_TIME_T
#define __HCC_TIME_T
typedef long time_t;
#endif
typedef unsigned long long ino_t;
#if defined(__linux__) && defined(__x86_64__)
typedef long blksize_t;
#else
typedef int blksize_t;
#endif
typedef long long blkcnt_t;
typedef unsigned int useconds_t;
#ifdef __APPLE__
typedef int suseconds_t;
typedef unsigned short mode_t;
typedef int dev_t;
typedef unsigned short nlink_t;
#else
/* glibc's, checked against gcc on x86_64 and AArch64 Linux */
typedef long suseconds_t;
typedef unsigned int mode_t;
typedef unsigned long dev_t;
#ifdef __x86_64__
typedef unsigned long nlink_t;
#else
typedef unsigned int nlink_t;
#endif
#endif

#endif

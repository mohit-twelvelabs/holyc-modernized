#ifndef __HCC_FCNTL_H
#define __HCC_FCNTL_H
#include <sys/types.h>

#define O_RDONLY   0x0000
#define O_WRONLY   0x0001
#define O_RDWR     0x0002
#define O_ACCMODE  0x0003

#ifdef __APPLE__
#define O_NONBLOCK 0x00000004
#define O_APPEND   0x00000008
#define O_CREAT    0x00000200
#define O_TRUNC    0x00000400
#define O_EXCL     0x00000800
#define O_NOCTTY   0x00020000
#define O_DIRECTORY 0x00100000
#define O_CLOEXEC  0x01000000
#define F_DUPFD_CLOEXEC 67
#else
#define O_CREAT    0x00000040
#define O_EXCL     0x00000080
#define O_NOCTTY   0x00000100
#define O_TRUNC    0x00000200
#define O_APPEND   0x00000400
#define O_NONBLOCK 0x00000800
#if defined(__aarch64__) || defined(IS_ARM_64)
#define O_DIRECTORY 0x00004000
#else
#define O_DIRECTORY 0x00010000
#endif
#define O_CLOEXEC  0x00080000
#define O_LARGEFILE 0
#define F_DUPFD_CLOEXEC 1030
#endif
#define O_NDELAY O_NONBLOCK

#define F_DUPFD 0
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4
#define FD_CLOEXEC 1

int open(const char *path, int flags, ...);
int openat(int fd, const char *path, int flags, ...);
int creat(const char *path, mode_t mode);
int fcntl(int fd, int cmd, ...);

#endif

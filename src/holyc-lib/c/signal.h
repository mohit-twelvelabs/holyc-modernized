#ifndef __HCC_SIGNAL_H
#define __HCC_SIGNAL_H

typedef int sig_atomic_t;
typedef void (*__hcc_sighandler_t)(int);

#define SIG_DFL ((__hcc_sighandler_t)0)
#define SIG_IGN ((__hcc_sighandler_t)1)
#define SIG_ERR ((__hcc_sighandler_t)-1)

/* The numbers both Apple's libc and glibc use */
#define SIGHUP  1
#define SIGINT  2
#define SIGQUIT 3
#define SIGILL  4
#define SIGTRAP 5
#define SIGABRT 6
#define SIGFPE  8
#define SIGKILL 9
#define SIGSEGV 11
#define SIGPIPE 13
#define SIGALRM 14
#define SIGTERM 15
#ifdef __APPLE__
#define SIGBUS  10
#define SIGUSR1 30
#define SIGUSR2 31
#define SIGCHLD 20
#else
#define SIGBUS  7
#define SIGUSR1 10
#define SIGUSR2 12
#define SIGCHLD 17
#endif

__hcc_sighandler_t signal(int sig, __hcc_sighandler_t handler);
int raise(int sig);

#endif

#ifndef __HCC_SETJMP_H
#define __HCC_SETJMP_H

/* The buffers are opaque to C: libc fills them. Each is at least the
 * size the host's own <setjmp.h> gives it. hcc treats every setjmp
 * spelling below as returning twice: nothing it puts in a register
 * across one is trusted after a longjmp. */
#if defined(__APPLE__) && defined(__aarch64__)
typedef int jmp_buf[48];
typedef int sigjmp_buf[48 + 1];
#elif defined(__APPLE__)
typedef int jmp_buf[37];
typedef int sigjmp_buf[37 + 1];
#else
/* glibc: struct __jmp_buf_tag[1], 200 bytes on x86_64, 312 on aarch64 */
typedef long jmp_buf[64];
typedef long sigjmp_buf[64];
#endif

int setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val);
int _setjmp(jmp_buf env);
void _longjmp(jmp_buf env, int val);
void siglongjmp(sigjmp_buf env, int val);
#ifdef __APPLE__
int sigsetjmp(sigjmp_buf env, int savemask);
#else
int __sigsetjmp(sigjmp_buf env, int savemask);
#define sigsetjmp(env, savemask) __sigsetjmp(env, savemask)
#endif

#endif

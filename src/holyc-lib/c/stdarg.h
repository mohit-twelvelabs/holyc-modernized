#ifndef __HCC_STDARG_H
#define __HCC_STDARG_H

#ifdef __HCC_C_VARARGS__
/* Apple AArch64: a variadic function's extra arguments sit on the
 * caller's stack in 8 byte slots (char/short as int, float as double),
 * and va_list is a plain pointer walking them. It is the platform's own
 * va_list, so it can be handed to vprintf and friends.
 * __builtin_va_region() is where the extra arguments begin. */
void *__builtin_va_region(void);
typedef char *va_list;
typedef char *__builtin_va_list;
typedef char *__gnuc_va_list;

#define va_start(ap, last) ((ap) = (char *)__builtin_va_region())
#define va_arg(ap, type)   (*(type *)(((ap) += 8) - 8))
#define va_copy(dst, src)  ((dst) = (src))
#define va_end(ap)         ((void)0)
#else
/* Elsewhere hcc still passes a C file's variadic arguments the HolyC
 * way: an implicit `argv` array of 8 byte slots (and `argc`, their
 * count). This va_list walks that array. It is NOT the platform's
 * va_list, so it cannot be passed to vprintf and friends. */
typedef unsigned long long *va_list;

#define va_start(ap, last) ((ap) = (va_list)argv)
#define va_arg(ap, type)   (*(type *)((ap)++))
#define va_copy(dst, src)  ((dst) = (src))
#define va_end(ap)         ((void)0)
#endif

#endif

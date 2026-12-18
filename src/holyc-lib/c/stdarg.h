#ifndef __HCC_STDARG_H
#define __HCC_STDARG_H

/* hcc passes a variadic function's extra arguments the HolyC way: an
 * implicit `argv` array of 8-byte slots (and `argc`, their count). A
 * va_list walks that array. It is NOT the platform's va_list, so it
 * cannot be passed to vprintf and friends. */
typedef unsigned long long *va_list;

#define va_start(ap, last) ((ap) = (va_list)argv)
#define va_arg(ap, type)   (*(type *)((ap)++))
#define va_copy(dst, src)  ((dst) = (src))
#define va_end(ap)         ((void)0)

#endif

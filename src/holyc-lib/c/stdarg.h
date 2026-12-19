#ifndef __HCC_STDARG_H
#define __HCC_STDARG_H

/* `...` is C's on every target (and `extern "c" ...` in HolyC): the
 * extra arguments arrive the platform C way and va_list is the
 * platform's own, so it can be handed to vprintf and friends.
 * __builtin_va_region() is where a function's extra arguments begin. */
void *__builtin_va_region(void);

#if defined(__APPLE__) && defined(__aarch64__)
/* Apple AArch64: the extra arguments sit on the caller's stack in 8
 * byte slots (char/short as int, float as double, a struct in as many
 * slots as it fills), and va_list is a plain pointer walking them.
 * __builtin_va_region() is the first of them. */
typedef char *va_list;
typedef char *__builtin_va_list;
typedef char *__gnuc_va_list;

#define va_start(ap, last) ((ap) = (char *)__builtin_va_region())
/* A struct over 16 bytes that is not an HFA travels as a pointer to a
 * copy; anything else takes its size rounded up to whole slots */
#define __hcc_va_slot(type) ((sizeof(type) + 7) & ~(unsigned long)7)
#define va_arg(ap, type)                                              \
    (*(type *)(__builtin_hcc_va_indirect(type)                        \
        ? *(char **)(((ap) += 8) - 8)                                 \
        : (((ap) += __hcc_va_slot(type)) - __hcc_va_slot(type))))
#define va_copy(dst, src)  ((dst) = (src))
#define va_end(ap)         ((void)0)

#elif defined(__aarch64__)
/* AAPCS64 (Linux): the prologue of a function that calls va_start
 * spills x0-x7 and q0-q7 to a save area and builds this record;
 * __builtin_va_region() is its address. Offsets are negative while
 * registers remain: __gr_top + __gr_offs is the next general register,
 * __vr_top + __vr_offs the next vector register (16 bytes each). */
typedef struct __hcc_va_list {
    void *__stack;
    void *__gr_top;
    void *__vr_top;
    int __gr_offs;
    int __vr_offs;
} va_list;
typedef va_list __builtin_va_list;
typedef va_list __gnuc_va_list;

/* A struct whose members came from separate registers has to be put
 * back together somewhere va_arg can point at. va_arg copies out of it
 * at once, so a few rotating slots suffice (not across threads). */
static char __hcc_va_tmp[4][64];
static int __hcc_va_turn;

static void *__hcc_va_next(va_list *ap, unsigned long size, int hfa,
                           int indirect)
{
    char *p;
    unsigned long n = (size + 7) & ~(unsigned long)7;
    if (hfa) {
        /* A float, a double or an HFA: one vector register a member */
        int count = hfa >> 8, el = hfa & 255;
        if (ap->__vr_offs + count * 16 <= 0) {
            char *src = (char *)ap->__vr_top + ap->__vr_offs;
            ap->__vr_offs += count * 16;
            if (count == 1) return src;
            p = __hcc_va_tmp[__hcc_va_turn++ & 3];
            for (int i = 0; i < count; i++)
                for (int b = 0; b < el; b++) p[i * el + b] = src[i * 16 + b];
            return p;
        }
        ap->__vr_offs = 0;
    } else {
        /* A struct over 16 bytes that is not an HFA travels as a
         * pointer to a copy */
        if (indirect) n = 8;
        if (ap->__gr_offs < 0 && ap->__gr_offs + (long)n <= 0) {
            p = (char *)ap->__gr_top + ap->__gr_offs;
            ap->__gr_offs += (int)n;
            return indirect ? *(char **)p : p;
        }
        /* Once one argument has gone to the stack, so do the rest */
        ap->__gr_offs = 0;
    }
    p = (char *)ap->__stack;
    ap->__stack = p + n;
    return indirect ? *(char **)p : p;
}

#define va_start(ap, last) ((ap) = *(va_list *)__builtin_va_region())
#define va_arg(ap, type)                                              \
    (*(type *)__hcc_va_next(&(ap), sizeof(type),                      \
                            __builtin_hcc_va_hfa(type),               \
                            __builtin_hcc_va_indirect(type)))
#define va_copy(dst, src)  ((dst) = (src))
#define va_end(ap)         ((void)0)

#else
/* x86_64 System V: the prologue of a function that calls va_start
 * spills the six integer argument registers and xmm0-7 (16 bytes
 * apart) to reg_save_area and builds this record. gp_offset runs to
 * 48 and fp_offset to 176 before arguments come from the stack. */
typedef struct __hcc_va_tag {
    unsigned int gp_offset;
    unsigned int fp_offset;
    void *overflow_arg_area;
    void *reg_save_area;
} va_list[1];
typedef va_list __builtin_va_list;
typedef va_list __gnuc_va_list;

/* A struct whose eightbytes came from different registers has to be
 * put back together somewhere va_arg can point at. va_arg copies out of
 * it at once, so a few rotating slots suffice (not across threads). */
static char __hcc_va_tmp[4][16];
static int __hcc_va_turn;

static void *__hcc_va_next(struct __hcc_va_tag *ap, unsigned long size,
                           int sse)
{
    char *p;
    unsigned long n = (size + 7) & ~(unsigned long)7;
    int eb = (int)(n / 8), nsse = 0, ngp = 0;
    if (!(sse & 4) && n <= 16) {
        for (int i = 0; i < eb; i++) {
            if (sse & (1 << i)) nsse++; else ngp++;
        }
        if (ap->gp_offset + ngp * 8 <= 48 &&
            ap->fp_offset + nsse * 16 <= 176) {
            p = __hcc_va_tmp[__hcc_va_turn++ & 3];
            for (int i = 0; i < eb; i++) {
                char *src;
                if (sse & (1 << i)) {
                    src = (char *)ap->reg_save_area + ap->fp_offset;
                    ap->fp_offset += 16;
                } else {
                    src = (char *)ap->reg_save_area + ap->gp_offset;
                    ap->gp_offset += 8;
                }
                if (eb == 1) return src;
                for (int b = 0; b < 8; b++) p[i * 8 + b] = src[b];
            }
            return p;
        }
    }
    p = (char *)ap->overflow_arg_area;
    ap->overflow_arg_area = p + n;
    return p;
}

#define va_start(ap, last)                                            \
    (*(ap) = *(struct __hcc_va_tag *)__builtin_va_region())
#define va_arg(ap, type)                                              \
    (*(type *)__hcc_va_next((ap), sizeof(type),                       \
                            __builtin_hcc_va_sse(type)))
#define va_copy(dst, src)  (*(dst) = *(src))
#define va_end(ap)         ((void)0)
#endif

#endif

/* Macros a header depends on stay C; header names are kept as the
 * header spells them, and the C file's own renamed names stay clear
 * of them. Token pastes in C make names, not HolyC keywords */
#include <stdio.h>
#define A 1 + 2
#define U (~0u)
#define FIELD class
#define X 1 /* a comment
              over two lines */
#include "07_header.h"
#undef X
int CAT_TEST;
#define CAT(a,b) a##b
int CAT(cla,ss) = 1;
int CAT(I,64) = 2;
int main(void) { struct HS s = {4}; int X = 5; printf("%d %u %d %d %d %d %d %d %d\n", hv(), hu(), s.class, class_, try_(1), hx(), X, class, I64); return 0; }

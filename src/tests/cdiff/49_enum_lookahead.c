/* An enumerator redefined in a block takes its new value straight
 * away. hcc keeps enumerators as macros and reads tokens ahead of the
 * parser, so a use already read ahead kept the old value - whether it
 * had been depended on how many tokens came before, so adding two lines
 * to a header hcc includes flipped test 35. Each block below puts the
 * use at a different distance from the enum. */
#include <stdio.h>

enum { V = 1 };

int main(void) {
    { enum { V = 2 }; printf("%d ", V); }
    { enum { V = 3 }; int a = V; printf("%d ", a); }
    { enum { V = 4 }; int a = 0, b = V; printf("%d ", a + b); }
    { enum { V = 5 }; int a = 0, b = 0, c = V; printf("%d ", a + b + c); }
    { enum { V = 6 }; int a = 0, b = 0, c = 0, d = V; printf("%d ", a + b + c + d); }
    { enum { V = 7, W = V + 1 }; printf("%d %d ", V, W); }
    { enum { V = 9 }; enum { U = V * 2 }; printf("%d ", U); }
    printf("%d\n", V);
    return 0;
}

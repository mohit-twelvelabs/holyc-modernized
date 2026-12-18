#include <stdio.h>
int main(void) {
#ifdef __HCC__
    puts("hcc");
#else
    puts("cc");
#endif
    return 0;
}

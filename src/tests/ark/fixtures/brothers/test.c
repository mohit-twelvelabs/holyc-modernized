#include <stdio.h>
#include "brothers.h"
int main(void) {
    printf("Cain brought %d\n", cain_offering());
    printf("Abel brought %d\n", abel_offering());
    return cain_offering() == 30 && abel_offering() == 700 ? 0 : 1;
}

/* HolyC words used as C names are renamed; the renaming must not make
 * two names one, even when one shadows the other */
#include <stdio.h>
struct S { int class; int class_; int class__; };
int I64 = 1, I64_ = 2;
int reg_ = 10;
int try_(int try) { return try * 2; }
int main(void) {
    struct S s = {1, 2, 3};
    int reg = 3;
    {
        int I64 = 7;
        printf("%d %d %d\n", reg, reg_, I64 + I64_);
    }
    printf("%d %d %d %d %d %d\n", s.class, s.class_, s.class__, I64, I64_,
           try_(21));
    return 0;
}

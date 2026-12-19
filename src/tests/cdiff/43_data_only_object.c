/* main for parts/43_data_only_object.c, a unit that holds only data */
#include <stdio.h>
extern int counter;
extern const unsigned char table[4];
extern const char *greeting;
extern int *hidden_ptr;
int main(void) {
    printf("%d %d %d %s %d\n", counter, table[0], table[3], greeting, *hidden_ptr);
    return 0;
}

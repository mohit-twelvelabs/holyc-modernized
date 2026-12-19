/* A char array's string inside braces is its whole initialiser:
 * crypto-algorithms' `BYTE key[3][10] = {{"Key"}, {"Wiki"}, {"Secret"}}`. */
#include <stdio.h>
#include <string.h>
typedef unsigned char BYTE;
int main(void) {
    BYTE key[3][10] = {{"Key"}, {"Wiki"}, {"Secret"}};
    char k2[2][6] = {"ab", "cde"};
    char one[8] = {"xyz"};
    static char sk[2][5] = {{"st"}, {"at"}};
    printf("%s %s %s %zu | %s %s | %s | %s %s\n", key[0], key[1], key[2], strlen((char *)key[2]),
           k2[0], k2[1], one, sk[0], sk[1]);
    return 0;
}

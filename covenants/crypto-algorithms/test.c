/* Runs every algorithm's own test file, each main renamed. aes_test.c
 * calls aes_decrypt_cbc, which aes.c defines but aes.h does not declare:
 * aes_extra.h does. */
#include "aes_extra.h"
#define main aes_main
#include "aes_test.c"
#undef main
#define main arcfour_main
#include "arcfour_test.c"
#undef main
#define main base64_main
#include "base64_test.c"
#undef main
#define main blowfish_main
#include "blowfish_test.c"
#undef main
#define main des_main
#include "des_test.c"
#undef main
#define main md2_main
#include "md2_test.c"
#undef main
#define main md5_main
#include "md5_test.c"
#undef main
#define main rot13_main
#include "rot-13_test.c"
#undef main
#define main sha1_main
#include "sha1_test.c"
#undef main
#define main sha256_main
#include "sha256_test.c"
#undef main

/* Each test prints its own verdict. Their mains' values are not used:
 * md2_test.c's main has no return, which is 0 only for the real main. */
int main(void) {
    char *none[] = { "test", 0 };
    aes_main(1, none); arcfour_main(); base64_main(); blowfish_main();
    des_main(); md2_main(); md5_main(); rot13_main(); sha1_main();
    sha256_main();
    return 0;
}

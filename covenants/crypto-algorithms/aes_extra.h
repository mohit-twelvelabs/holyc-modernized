/* aes.c defines aes_decrypt_cbc and aes_test.c calls it, but aes.h does
 * not declare it. A header, not a line in test.c: Baptize keeps test.c's
 * #includes as C ahead of its code, so a declaration between two of
 * them would come after the file that needs it */
#ifndef AES_EXTRA_H
#define AES_EXTRA_H
#include "aes.h"
int aes_decrypt_cbc(const BYTE in[], size_t in_len, BYTE out[],
                    const WORD key[], int keysize, const BYTE iv[]);
#endif

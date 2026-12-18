/* zlib_use.HC's twin, built by cc: its output is the expected output */
#include <stdio.h>
#include <string.h>
#include <zlib.h>

int main(void) {
    const char *text = "In the beginning God created the heaven and the earth. "
                       "And the earth was without form, and void.";
    unsigned long n = strlen(text) + 1;
    unsigned char packed[256], back[256];
    unsigned long plen = 256, blen = 256;
    int rc = compress(packed, &plen, (const unsigned char *)text, n);
    printf("compress rc=%d %ld -> %ld bytes\n", rc, (long)n, (long)plen);
    rc = uncompress(back, &blen, packed, plen);
    printf("uncompress rc=%d %ld bytes: %s\n", rc, (long)blen, (char *)back);
    printf("zlib %s crc32=%lx adler32=%lx\n", zlibVersion(),
           (unsigned long)crc32(0, (const unsigned char *)text, n - 1),
           (unsigned long)adler32(1, (const unsigned char *)text, n - 1));
    return 0;
}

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

    z_stream zs;
    memset(&zs, 0, sizeof(z_stream));
    rc = deflateInit(&zs, Z_BEST_COMPRESSION);
    printf("sizeof(z_stream)=%d deflateInit rc=%d\n", (int)sizeof(z_stream), rc);
    zs.next_in = (unsigned char *)text;
    zs.avail_in = n;
    zs.next_out = packed;
    zs.avail_out = 256;
    rc = deflate(&zs, Z_FINISH);
    printf("deflate rc=%d in=%ld out=%ld avail_out=%d\n", rc,
           (long)zs.total_in, (long)zs.total_out, (int)zs.avail_out);
    plen = zs.total_out;
    deflateEnd(&zs);

    memset(&zs, 0, sizeof(z_stream));
    memset(back, 0, 256);
    rc = inflateInit(&zs);
    zs.next_in = packed;
    zs.avail_in = plen;
    zs.next_out = back;
    zs.avail_out = 256;
    rc = inflate(&zs, Z_FINISH);
    printf("inflate rc=%d out=%ld adler=%lx: %s\n", rc, (long)zs.total_out,
           (unsigned long)zs.adler, (char *)back);
    inflateEnd(&zs);
    return 0;
}

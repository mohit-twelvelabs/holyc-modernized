// A third-party C header, unmodified, from HolyC: the system's zlib.h
#include <zlib.h>

U0 Main()
{
  U8 *text = "In the beginning God created the heaven and the earth. "
             "And the earth was without form, and void.";
  U64 n = StrLen(text) + 1;
  U8 packed[256], back[256];
  U64 plen = 256, blen = 256;
  I32 rc = compress(packed, &plen, text, n);
  "compress rc=%d %d -> %d bytes\n", rc, n, plen;
  rc = uncompress(back, &blen, packed, plen);
  "uncompress rc=%d %d bytes: %s\n", rc, blen, back;
  "zlib %s crc32=%x adler32=%x\n", zlibVersion(),
    crc32(0, text, n - 1), adler32(1, text, n - 1);
}

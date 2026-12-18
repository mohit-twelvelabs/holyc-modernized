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

  // The stream API: zlib checks sizeof(z_stream) that deflateInit (a C
  // function-like macro) passes, so a wrong struct layout fails here.
  z_stream zs;
  MemSet(&zs, 0, sizeof(z_stream));
  rc = deflateInit(&zs, Z_BEST_COMPRESSION);
  "sizeof(z_stream)=%d deflateInit rc=%d\n", sizeof(z_stream), rc;
  zs.next_in = text;
  zs.avail_in = n;
  zs.next_out = packed;
  zs.avail_out = 256;
  rc = deflate(&zs, Z_FINISH);
  "deflate rc=%d in=%d out=%d avail_out=%d\n", rc, zs.total_in,
    zs.total_out, zs.avail_out;
  plen = zs.total_out;
  deflateEnd(&zs);

  MemSet(&zs, 0, sizeof(z_stream));
  MemSet(back, 0, 256);
  rc = inflateInit(&zs);
  zs.next_in = packed;
  zs.avail_in = plen;
  zs.next_out = back;
  zs.avail_out = 256;
  rc = inflate(&zs, Z_FINISH);
  "inflate rc=%d out=%d adler=%x: %s\n", rc, zs.total_out, zs.adler, back;
  inflateEnd(&zs);
}

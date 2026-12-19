// zlib: the deflate compression library, its 15 C files built one by one
Name("zlib");
Version("1.3.1");
About("compression library (deflate, gzip)");
Source("https://github.com/madler/zlib.git",
       "51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf");
C("adler32.c compress.c crc32.c deflate.c trees.c zutil.c");
C("gzclose.c gzlib.c gzread.c gzwrite.c");
C("infback.c inffast.c inflate.c inftrees.c uncompr.c");
Test("test/example.c");
// what zlib's configure would find
Defines("HAVE_UNISTD_H");

// lz4: fast lossless compression, by Yann Collet
Name("lz4");
Version("1.10.0");
About("LZ4 fast compression");
Source("https://github.com/lz4/lz4.git",
       "ebb370ca83af193212df4dcbadcc5d87bc0de2f0");
C("lib/lz4.c lib/lz4hc.c");
Include("lib");
// lz4's own example round-trips a buffer through the block API
Test("examples/simple_buffer.c");

// xxHash: extremely fast non-cryptographic hashes
Name("xxhash");
Version("0.8.3");
About("XXH32, XXH64 and XXH3 hashes");
Source("https://github.com/Cyan4973/xxHash.git",
       "e626a72bc2321cd320e953a0ccf1584cad60f363");
// the test defines XXH_IMPLEMENTATION and so holds the library itself
// (xxhash.c is that and nothing else); it checks every hash against
// its table of known vectors
Test("tests/sanity_test.c");
Timeout(300);

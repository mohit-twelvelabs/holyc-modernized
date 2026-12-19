// crypto-algorithms: Brad Conte's standalone hash and cipher code
Name("crypto-algorithms");
Version("0.0.0-cfbde48");
About("AES, DES, Blowfish, ARCFOUR, MD2, MD5, SHA-1, SHA-256, Base64, ROT-13");
Source("https://github.com/B-Con/crypto-algorithms.git",
       "cfbde48414baacf51fc7c74f275190881f037d32");
C("aes.c arcfour.c base64.c blowfish.c des.c md2.c md5.c rot-13.c sha1.c sha256.c");
// each algorithm ships its own *_test.c with a main; the driver runs all
Test(Mine("test.c"));

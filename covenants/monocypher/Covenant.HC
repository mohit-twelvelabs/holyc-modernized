// Monocypher: a small, audited cryptographic library
Name("monocypher");
Version("4.0.2");
About("ChaCha20, Poly1305, BLAKE2b, Argon2, X25519, EdDSA");
Source("https://github.com/LoupVaillant/Monocypher.git",
       "0d85f98c9d9b0227e42cf795cb527dff372b40a4");
C("src/monocypher.c src/optional/monocypher-ed25519.c tests/utils.c");
Include("src src/optional tests");
// the test vectors checked in for TrustInSoft CI
Test("tests/tis-ci.c");
Timeout(300);

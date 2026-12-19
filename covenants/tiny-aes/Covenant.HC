// tiny-AES-c: AES-128/192/256 in ECB, CBC and CTR modes
Name("tiny-aes");
Version("1.0.0-34-g2385675");
About("AES encryption (ECB, CBC, CTR)");
Source("https://github.com/kokke/tiny-AES-c.git",
       "23856752fbd139da0b8ca6e471a13d5bcc99a08d");
C("aes.c");
Test("test.c");

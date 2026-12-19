// inih: a simple .INI file parser
Name("inih");
Version("r58");
About("INI file parser");
Source("https://github.com/benhoyt/inih.git",
       "5cc5e2c24642513aaa5b19126aad42d0e4e0923e");
C("ini.c");
Test("tests/unittest.c");
// it reads the .ini files beside it
RunIn("tests");

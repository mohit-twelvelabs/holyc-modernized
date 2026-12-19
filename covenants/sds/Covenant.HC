// sds: Simple Dynamic Strings, the string library of Redis
Name("sds");
Version("2.0.0");
About("dynamic strings in C (Redis)");
Source("https://github.com/antirez/sds.git",
       "f74b9b785b63c6d8ea312d7e7864df5267149c85");
// its own test suite is sds.c itself, built with SDS_TEST_MAIN
Test("sds.c");
Defines("SDS_TEST_MAIN");

// parson: a JSON library in C
Name("parson");
Version("1.5.4");
About("JSON parser and serializer");
Source("https://github.com/kgabis/parson.git",
       "ec53fb6528b45811df9db0db22cab96a94a96a11");
C("parson.c");
Test("tests.c");
// its main is tests_main unless TESTS_MAIN; it reads tests/*.txt
Defines("TESTS_MAIN");
RunIn(".");

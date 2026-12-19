// utf8proc: Unicode normalization, case folding and properties
Name("utf8proc");
Version("2.10.0");
About("UTF-8 Unicode processing");
Source("https://github.com/JuliaStrings/utf8proc.git",
       "a1b99daa2a3393884220264c927a48ba1251a9c6");
// utf8proc.c includes the generated tables, utf8proc_data.c
C("utf8proc.c test/tests.c");
Defines("UTF8PROC_STATIC");
Test("test/misc.c");

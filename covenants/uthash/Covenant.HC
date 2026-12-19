// uthash: hash tables, lists, dynamic arrays and strings as C macros
Name("uthash");
Version("2.3.0");
About("uthash, utlist, utarray, utstring");
Source("https://github.com/troydhanson/uthash.git",
       "e493aa90a2833b4655927598f169c31cfcdf7861");
Include("src");
// header-only: all of it expands into the test, which Baptize converts
Test(Mine("test.c"));

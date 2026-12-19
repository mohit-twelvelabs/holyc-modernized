// fe: a tiny embeddable Lisp, by rxi
Name("fe");
Version("0.0.0-ed4cda9");
About("a tiny, embeddable Lisp");
Source("https://github.com/rxi/fe.git",
       "ed4cda96bd582cbb08520964ba627efb40f3dd91");
C("src/fe.c");
Include("src");
Test(Mine("test.c"));
// the test reads fe's own example programs
RunIn("scripts");
Timeout(300);

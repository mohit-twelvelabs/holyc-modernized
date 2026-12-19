// TinyExpr: a recursive-descent math expression evaluator
Name("tinyexpr");
Version("1.0.0");
About("math expression parser and evaluator");
Source("https://github.com/codeplea/tinyexpr.git",
       "ba2e32bbcc2d1e644a7e132d24c2f542821cabe0");
C("tinyexpr.c");
Test("smoke.c");
// its smoke test prints how long each group took
Mask("[0-9]+ms$");

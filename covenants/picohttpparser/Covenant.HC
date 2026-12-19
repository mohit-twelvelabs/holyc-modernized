// picohttpparser: the tiny HTTP parser from H2O
Name("picohttpparser");
Version("1.5");
About("HTTP request, response and chunked-body parser");
Source("https://github.com/h2o/picohttpparser.git",
       "54413dc68acd3aca70317d3c0a8c1d45819c9de2");
C("picohttpparser.c");
// its own test.c needs the picotest submodule
Test(Mine("test.c"));

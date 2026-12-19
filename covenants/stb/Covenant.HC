// stb: Sean Barrett's single-file libraries; here stb_ds
Name("stb");
Version("0.0.0-2186693");
About("stb_ds dynamic arrays and hash maps");
Source("https://github.com/nothings/stb.git",
       "21866938dc8288aec83f31bb02e655a0d3847cd7");
// header-only: the test defines the implementations, so they are
// what Baptize converts
Test(Mine("test.c"));

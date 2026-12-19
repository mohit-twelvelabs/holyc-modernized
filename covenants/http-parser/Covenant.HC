// http-parser: Node.js's HTTP request and response parser
Name("http-parser");
Version("2.9.4");
About("HTTP message parser");
Source("https://github.com/nodejs/http-parser.git",
       "2343fd6b5214b2ded2cdcf76de2bf60903bb90cd");
C("http_parser.c");
Test("test.c");
Timeout(300);

// map: a type-safe generic hash map, by rxi
Name("map");
Version("0.1.0-d6c355f");
About("a type-safe hash map for C");
Source("https://github.com/rxi/map.git",
       "d6c355fcfb35e5bf71905c0c28ccee34694b4a95");
C("src/map.c");
Include("src");
Test(Mine("test.c"));

// md4c: a CommonMark Markdown parser, with its HTML renderer
Name("md4c");
Version("0.5.2");
About("Markdown to HTML");
Source("https://github.com/mity/md4c.git",
       "729e6b8b320caa96328968ab27d7db2235e4fb47");
C("src/md4c.c src/md4c-html.c src/entity.c");
Include("src");
Test(Mine("test.c"));

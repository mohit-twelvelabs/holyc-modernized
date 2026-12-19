// Two C files that each keep a `static` function and variable of the
// same names: `static` keeps each one to its own file, so they link
Name("brothers");
C("cain.c abel.c");
Test("test.c");

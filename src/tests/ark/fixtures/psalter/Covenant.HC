// A C library with its own test program
Name("psalter");
Version("1.0.0");
C("psalter.c");
Test("test/psalter_test.c");
Include("include");
// both must reach cc and hcc, or psalm 150 is missing; calls add up
Defines("PSALTER_PRAISE");
Defines("PSALTER_LOUD");

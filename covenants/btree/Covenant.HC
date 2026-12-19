// btree.c: a B-tree for C, by tidwall
Name("btree");
Version("0.6.1");
About("B-tree with copy-on-write clones");
Source("https://github.com/tidwall/btree.c.git",
       "9dbe6334730da5621d6bf17e4a34708bab16ffe3");
C("btree.c");
Test("tests/test_btree.c");
// as tests/run.sh builds it: btree_sane() and friends come in
Defines("BTREE_TEST_PRIVATE_FUNCTIONS TEST_DEBUG");

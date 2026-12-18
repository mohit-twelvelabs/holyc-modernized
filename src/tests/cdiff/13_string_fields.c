/* String literals initialising char array fields, local and global,
 * and function pointer types with `...` at file scope */
struct T { char s[16]; int x; };
struct U { int a; char tag[4]; char name[10]; };
struct T gt = {"hello", 42};
struct U gu = { 1, "ab", "abcdefg" };
int (*pf)(const char *, ...) = &printf;

int main(void)
{
  struct T lt = {"world", 7};
  struct U lu = { 2, "xyz", "hi\tthere" };
  struct T arr[2] = { {"one", 1}, {"two", 2} };
  pf("%s %d %s %d %d\n", gt.s, gt.x, lt.s, lt.x, (int)sizeof gt);
  pf("%d %s %s %d %s %s\n", gu.a, gu.tag, gu.name, lu.a, lu.tag, lu.name);
  pf("%s %d %s %d %d\n", arr[0].s, arr[0].x, arr[1].s, arr[1].x, lt.s[5]);
  return 0;
}

/* Block-scoped struct tags, file-scope compound literals, #line,
 * __builtin_expect and GNU statement expressions */
#define MAX(a, b) ({ int _a = (a), _b = (b); _a > _b ? _a : _b; })

struct T { int x; };
struct P { int a, b; };
struct P *gp = &(struct P){ 3, 4 };
int *gi = (int []){ 7, 8, 9 };

static int calls;
static int f(int x) { calls++; return x; }

int main(void)
{
  struct T v;
  v.x = 2;
  {
    struct T { int y, z; } inner = { 5, 6 };
    printf("%d %d %d\n", inner.y, inner.z, (int)sizeof(struct T));
  }
  printf("%d %d\n", v.x, (int)sizeof(struct T));
  printf("%d %d %d\n", gp->a + gp->b, gi[2], (int)sizeof(*gp));
#line 500
  printf("%d\n", __LINE__);
  if (__builtin_expect(v.x == 2, 1)) printf("expected\n");
  int m = MAX(f(3), f(9));
  int s = ({ int t = 0; for (int i = 0; i < 5; i++) t += i; t; });
  printf("%d %d %d\n", m, s, calls);
  return 0;
}

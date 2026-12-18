/* Brace elision, {0}, short strings in bigger arrays */
struct P2 { int x; int y; };
struct Line2 { struct P2 a; struct P2 b; int w; };
char gbuf[8] = "hi";
char gnext[4] = "zz";
struct Line2 gl = {0};
int gm[2][3] = {0};
int gm2[2][2] = {1,2,3,4};

int main(void)
{
  struct Line2 l = {0};
  int m[2][3] = {0};
  int m2[2][2] = {1,2,3,4};
  struct Line2 l2 = {1,2,3,4,5};
  char buf[8] = "hi";
  struct Line2 e = {};
  int k;
  printf("%d %d %d %d\n", l.a.x, l.b.y, l.w, m[1][2]);
  printf("%d %d %d %d\n", m2[0][0], m2[0][1], m2[1][0], m2[1][1]);
  printf("%d %d %d %d %d\n", l2.a.x, l2.a.y, l2.b.x, l2.b.y, l2.w);
  printf("%d %d\n", (int)sizeof(buf), (int)sizeof(gbuf));
  for (k = 0; k < 8; k++) printf("%d ", buf[k] + gbuf[k]);
  printf("\n");
  gbuf[7] = 'q';
  printf("%s %d %d %d\n", gnext, gl.a.x, gm[1][2], gm2[1][1]);
  printf("%d\n", e.w);
  return 0;
}

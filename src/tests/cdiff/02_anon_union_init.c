/* Positional init across anonymous unions; elided struct arrays */
struct P3 { int x; int y; };
struct AU { int a; union { int b; float c; }; int d; };
struct AU gau = {1, 2, 3};
struct P3 gpts[3] = {1, 2, 3, 4, 5};
struct W { struct P3 p; int arr[3]; int z; };
struct W gw = {1, 2, 3, 4, 5, 6};

int main(void)
{
  struct AU au = {1, 2, 3};
  struct P3 pts[3] = {1, 2, 3, 4, 5};
  struct W w = {1, 2, 3, 4, 5, 6};
  struct W w2 = {{7}, {8, 9}, 10};
  struct W w3 = {1, 2, .z = 9};
  printf("%d %d %d | %d %d %d\n", au.a, au.b, au.d, gau.a, gau.b, gau.d);
  printf("%d %d %d %d %d %d\n", pts[0].x, pts[1].y, pts[2].x, pts[2].y, gpts[2].x, gpts[1].x);
  printf("%d %d %d %d %d %d | %d\n", w.p.x, w.p.y, w.arr[0], w.arr[2], w.z, gw.z, gw.arr[1]);
  printf("%d %d %d %d %d\n", w2.p.x, w2.p.y, w2.arr[0], w2.arr[1], w2.z);
  printf("%d %d %d %d\n", w3.p.x, w3.p.y, w3.arr[0], w3.z);
  return 0;
}

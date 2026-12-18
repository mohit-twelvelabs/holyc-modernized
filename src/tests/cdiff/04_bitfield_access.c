/* Bitfields through pointers, arrays, non-constant initialisers */
struct R { unsigned lo:4; int mid:6; unsigned hi:22; };
int id(int x) { return x; }

int main(void)
{
  struct R r = {id(7), id(-5), 99};
  struct R *p = &r;
  struct R arr[3];
  int i;
  for (i = 0; i < 3; i++) { arr[i].lo = i + 1; arr[i].mid = -i; arr[i].hi = i * 1000; }
  p->mid -= 20; p->lo |= 8; p->hi = p->hi * 2;
  printf("%d %d %d\n", (int)p->lo, (int)p->mid, (int)p->hi);
  printf("%d %d %d %d\n", (int)arr[2].lo, (int)arr[2].mid, (int)arr[1].hi, (int)(arr[0].lo + arr[1].lo + arr[2].lo));
  if (r.mid < 0) printf("neg\n");
  return 0;
}

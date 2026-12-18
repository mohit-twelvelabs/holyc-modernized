/* Bitfield writes as expressions; single evaluation of the lvalue */
struct X { unsigned a:4; int b:5; unsigned refs:7; };
int calls;
struct X gx;
struct X *get(void) { calls++; return &gx; }

int main(void)
{
  struct X s, t, arr[4];
  int i = 0, x, y, n = 0;
  s.a = 0; s.b = 0; s.refs = 3; t.a = 0; t.b = 0; t.refs = 0;
  for (x = 0; x < 4; x++) { arr[x].a = 0; arr[x].b = 0; arr[x].refs = 0; }
  t.a = s.a = 17;
  printf("%d %d\n", (int)t.a, (int)s.a);
  x = s.b++; y = s.b;
  printf("%d %d\n", x, y);
  s.b = 15; x = ++s.b;
  printf("%d %d\n", x, (int)s.b);
  while (s.refs--) n++;
  printf("%d %d\n", n, (int)s.refs);
  s.refs = 2;
  if (--s.refs == 1) printf("one\n");
  arr[i++].a = 5; arr[i++].a = 6;
  printf("%d %d %d %d\n", i, (int)arr[0].a, (int)arr[1].a, (int)arr[2].a);
  get()->refs |= 3; get()->b += 2;
  printf("%d %d %d\n", calls, (int)gx.refs, (int)gx.b);
  x = (s.b = -20);
  printf("%d %d\n", x, (int)s.b);
  x = (s.a += 20);
  printf("%d\n", x);
  return 0;
}

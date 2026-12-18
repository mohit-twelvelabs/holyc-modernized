/* Bitfield layout, signedness, unit sharing, globals */
struct A { unsigned a:3; unsigned b:5; int c:4; unsigned d:20; };
struct B { char x; int f:7; char y; };
struct C { unsigned long long lo:40; unsigned long long hi:24; };
struct D { unsigned short p:4; unsigned short :0; unsigned short q:4; };
struct E { int a:3; int :5; int b:3; };
struct F { unsigned char flag:1; unsigned int big:31; };
struct A ga = {5, 17, -3, 1000};
struct C gc = {.hi = 0xABCDEF, .lo = 0x123456789A};

int main(void)
{
  struct A a = {1, 2, 3, 4};
  struct B b; b.x = 1; b.f = -10; b.y = 2;
  struct C c; c.lo = 0xFFFFFFFFFFULL; c.hi = 5;
  struct D d; d.p = 9; d.q = 15;
  struct F f = {.big = 123456, .flag = 1};
  printf("%d %d %d %d %d %d\n", (int)sizeof(struct A), (int)sizeof(struct B), (int)sizeof(struct C), (int)sizeof(struct D), (int)sizeof(struct E), (int)sizeof(struct F));
  printf("%d %d %d %d\n", (int)a.a, (int)a.b, (int)a.c, (int)a.d);
  a.a = 9; a.b += 30; a.c = -8; a.d++; ++a.d;
  printf("%d %d %d %d\n", (int)a.a, (int)a.b, (int)a.c, (int)a.d);
  printf("%d %d %d\n", (int)b.x, (int)b.f, (int)b.y);
  printf("%lld %lld\n", (long long)c.lo, (long long)c.hi);
  printf("%d %d\n", (int)d.p, (int)d.q);
  printf("%d %d %d %d | %llx %llx\n", (int)ga.a, (int)ga.b, (int)ga.c, (int)ga.d, (unsigned long long)gc.lo, (unsigned long long)gc.hi);
  printf("%d %d\n", (int)f.flag, (int)f.big);
  unsigned int *raw = (unsigned int *)&a; printf("%u\n", *raw);
  return 0;
}

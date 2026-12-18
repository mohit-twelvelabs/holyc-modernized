/* C's integer conversions: narrow types promote to int, unsigned
 * arithmetic wraps at its width, mixed signed/unsigned compares as
 * unsigned, and stores truncate. */
int main(void)
{
  int imax = 2147483647;
  unsigned int u = 0;
  unsigned char uc = 200;
  signed char sc = -100;
  short sh = 30000;
  unsigned short us = 65535;
  int i = -7;
  long long ll;
  unsigned int u2;

  printf("%d\n", (int)(unsigned)(imax + 0u + 1u));
  printf("%u %lld\n", u - 1, (long long)(u - 1));
  ll = u - 1; printf("%lld\n", ll);
  printf("%d %d\n", uc + 100, (unsigned char)(uc + 100));
  printf("%d %d\n", sc - 100, (signed char)(sc - 100));
  printf("%d %d\n", sh + sh, (short)(sh + sh));
  printf("%d\n", us + 1);
  printf("%d %d\n", -1 < 1u, -1 < 1);
  printf("%d %d %d %d\n", i / 2, i % 2, i >> 1, (int)((unsigned)i >> 28));
  u2 = 3000000000u; printf("%u %lld\n", u2, (long long)u2);
  printf("%u\n", u2 * 2u);
  printf("%lld\n", (long long)(u2 + u2));
  ll = (int)u2; printf("%lld\n", ll);
  printf("%d\n", (int)sizeof(uc + uc));
  printf("%d\n", (int)sizeof('a'));
  printf("%llu\n", (unsigned long long)-1);
  printf("%d\n", (unsigned char)-1 == 255);
  printf("%d\n", ~0u > 0);
  printf("%d\n", (char)0x80 < 0);
  return 0;
}

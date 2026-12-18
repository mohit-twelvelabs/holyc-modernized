// HolyC calling a C library through a C header found with -I
#include <temple.h>

I32 Twice(I32 d, U0 *ctx)
{
  I64 *calls = ctx;
  *calls += 1;
  return d * 2;
}

U0 Main()
{
  Vec2 a, b;
  a.x = 1.5; a.y = 2; b.x = 0.25; b.y = 40;
  Vec2 c = vec2Add(a, b);
  "%.2f %.2f\n", c.x, c.y;
  Offering o = offeringMake(7, "TempleOS", 3.9);
  "%d %s %.1f %d\n", o.id, o.name, o.weight, offeringScore(o);
  I64 calls = 0;
  "%d %d\n", forEachDigit(640480, &Twice, &calls), calls;
}

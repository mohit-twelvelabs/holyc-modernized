#include <string.h>
#include "inc/temple.h"
Vec2 vec2Add(Vec2 a, Vec2 b) { Vec2 r = {a.x + b.x, a.y + b.y}; return r; }
Offering offeringMake(long id, const char *name, double weight)
{
  Offering o; o.id = id; strncpy(o.name, name, sizeof o.name - 1);
  o.name[sizeof o.name - 1] = 0; o.weight = weight; return o;
}
long offeringScore(Offering o) { return o.id * 1000 + (long)strlen(o.name) * 10 + (long)o.weight; }
int forEachDigit(long n, int (*f)(int, void *), void *ctx)
{
  int sum = 0;
  do { sum += f((int)(n % 10), ctx); n /= 10; } while (n);
  return sum;
}

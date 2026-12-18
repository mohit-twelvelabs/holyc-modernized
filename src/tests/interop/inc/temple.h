/* A plain C header, found only through `hcc -I` */
typedef struct { double x, y; } Vec2;
typedef struct { long id; char name[24]; double weight; } Offering;
Vec2 vec2Add(Vec2 a, Vec2 b);
Offering offeringMake(long id, const char *name, double weight);
long offeringScore(Offering o);
int  forEachDigit(long n, int (*f)(int digit, void *ctx), void *ctx);

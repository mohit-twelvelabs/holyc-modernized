#include "abi.h"
S4 mk4(int a) { S4 s = {a}; return s; }
S16 mk16(long a, long b) { S16 s = {a, b}; return s; }
S24 mk24(long a, long b, long c) { S24 s = {a, b, c}; return s; }
Mixed mkmix(char c, long l, int i) { Mixed m = {c, l, i}; return m; }
F2 mkf2(float x, float y) { F2 f = {x, y}; return f; }
D3 mkd3(double x, double y, double z) { D3 d = {x, y, z}; return d; }
F4 mkf4(float a, float b, float c, float d) { F4 f = {a, b, c, d}; return f; }
Big mkbig(const char *s) { Big b; int i; for (i = 0; i < 40; i++) b.s[i] = s[i % 5]; return b; }
long sum4(S4 s) { return s.a; }
long sum16(S16 s) { return s.a * 10 + s.b; }
long sum24(S24 s) { return s.a * 100 + s.b * 10 + s.c; }
long summix(Mixed m) { return m.c * 1000 + m.l * 10 + m.i; }
double sumf2(F2 f) { return f.x * 10 + f.y; }
double sumd3(D3 d) { return d.x * 100 + d.y * 10 + d.z; }
double sumf4(F4 f) { return f.x * 1000 + f.y * 100 + f.z * 10 + f.w; }
long bigsum(Big b) { long s = 0; int i; for (i = 0; i < 40; i++) s += b.s[i]; return s; }
long many(int a, S16 s, double d, S24 t, F2 f, int z) { return a + sum16(s) + (long)d + sum24(t) + (long)sumf2(f) + z; }
long cb(long (*f)(S24, D3), S24 s, D3 d) { return f(s, d) + 1; }

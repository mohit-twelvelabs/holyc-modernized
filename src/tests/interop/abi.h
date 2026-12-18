typedef struct { int a; } S4;
typedef struct { long a, b; } S16;
typedef struct { long a, b, c; } S24;
typedef struct { char c; long l; int i; } Mixed;  /* 24 bytes, padding */
typedef struct { float x, y; } F2;
typedef struct { double x, y, z; } D3;               /* HFA */
typedef struct { float x, y, z, w; } F4;              /* HFA */
typedef struct { char s[40]; } Big;

S4 mk4(int a); S16 mk16(long a, long b); S24 mk24(long a, long b, long c);
Mixed mkmix(char c, long l, int i); F2 mkf2(float x, float y);
D3 mkd3(double x, double y, double z); F4 mkf4(float a, float b, float c, float d);
Big mkbig(const char *s);
long sum4(S4 s); long sum16(S16 s); long sum24(S24 s); long summix(Mixed m);
double sumf2(F2 f); double sumd3(D3 d); double sumf4(F4 f); long bigsum(Big b);
long many(int a, S16 s, double d, S24 t, F2 f, int z);
long cb(long (*f)(S24, D3), S24 s, D3 d);

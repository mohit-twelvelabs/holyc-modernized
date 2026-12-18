#define V 1
#undef V
#define V 2
#define SUM 1 + 2
struct pt { int x, y; } ;
extern struct pt origin;
int logit(const char *fmt, ...);
int sum_rows(int (*m)[3], int n);
int (*get_op(int which))(int, int);
enum mode { M_A = 1, M_B = 200 };

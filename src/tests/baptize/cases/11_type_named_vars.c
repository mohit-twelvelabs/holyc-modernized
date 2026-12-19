/* C keeps tags apart from variables; HolyC does not. A variable named
 * like a type (lua's local `tm` beside time.h's `struct tm`) is renamed */
#include <stdio.h>
#include <time.h>
/* A global named like a type keeps its name, its link name; the type
 * moves aside instead (parson's json_string() beside struct json_string) */
struct js { int n; };
int js(struct js *p) { return p->n * 2; }
struct cnt { int v; };
int cnt = 4;
typedef struct Node { int v; } Node;
static int Node_count(int tm) { return tm + 1; }
int main(void) {
    int tm = 3;
    int Node = 4;
    struct tm *p = NULL;
    tm = tm + Node_count(tm) + Node;
    printf("%d %d\n", tm, p == NULL);
    { struct js a = {5}; printf("%d %d\n", js(&a), cnt); }
    return 0;
}


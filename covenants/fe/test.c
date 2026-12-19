/* Runs fe's example programs, the way its standalone main does */
#include <stdio.h>
#include <setjmp.h>
#include "fe.h"

static char buf[64000];
static jmp_buf on_error;

static void onerror(fe_Context *ctx, const char *msg, fe_Object *cl) {
    (void)ctx; (void)cl;
    printf("error: %s\n", msg);
    longjmp(on_error, 1);
}

static int run(fe_Context *ctx, const char *path) {
    FILE *volatile fp = fopen(path, "rb");
    if (!fp) { printf("cannot open %s\n", path); return 1; }
    printf("== %s\n", path);
    int gc = fe_savegc(ctx);
    if (setjmp(on_error)) { fclose(fp); return 1; }
    for (;;) {
        fe_restoregc(ctx, gc);
        fe_Object *obj = fe_readfp(ctx, fp);
        if (!obj) break;
        fe_eval(ctx, obj);
    }
    fclose(fp);
    return 0;
}

int main(void) {
    fe_Context *ctx = fe_open(buf, sizeof(buf));
    fe_handlers(ctx)->error = onerror;
    int bad = run(ctx, "fib.fe") + run(ctx, "macros.fe");
    fe_close(ctx);
    return bad;
}

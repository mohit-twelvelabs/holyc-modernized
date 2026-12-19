/* <setjmp.h>, <signal.h> and <memory.h>: lua and fe unwind with longjmp,
 * lua keeps a sig_atomic_t, crypto-algorithms includes <memory.h>. */
#include <stdio.h>
#include <setjmp.h>
#include <signal.h>
#include <memory.h>
static jmp_buf env;
static volatile sig_atomic_t got;
static void on(int s) { got = s; }
static void deep(int n) { if (n == 0) longjmp(env, 42); deep(n - 1); }
int main(void) {
    volatile int tries = 0;
    int r = setjmp(env);
    tries++;
    if (r == 0) deep(5);
    signal(SIGUSR1, on);
    raise(SIGUSR1);
    char b[4]; memset(b, 'x', 3); b[3] = 0;
    printf("%d %d %d %s %d\n", r, tries, got == SIGUSR1, b, (int)(sizeof(jmp_buf) >= 148));
    return 0;
}

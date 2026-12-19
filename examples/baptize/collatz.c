/* A small C program to baptize:  hcc -baptize collatz.c -o collatz.HC */
#include <stdio.h>

struct stats { unsigned long steps; unsigned long peak; };

static struct stats collatz(unsigned long n) {
    struct stats s = {0, n};
    while (n != 1) {
        n = (n % 2) ? 3 * n + 1 : n / 2;
        if (n > s.peak) s.peak = n;
        s.steps++;
    }
    return s;
}

int main(void) {
    for (unsigned long n = 25; n <= 30; n++) {
        struct stats s = collatz(n);
        printf("%lu: %lu steps, peak %lu\n", n, s.steps, s.peak);
    }
    return 0;
}
